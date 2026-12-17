//! Live parts information tool: lifecycle status, availability, prices and
//! datasheets of manufacturer parts.

use serde_json::{json, Value as J};

use super::{a, b, int, obj, project_sel, s, Out, Tool};
use crate::bail;
use crate::ctx::Ctx;
use crate::model::{self, content, Circuit};
use crate::sexpr::S;
use crate::util::{self, opt_bool, R};

/// Register the tools.
pub fn register(tools: &mut Vec<Tool>) {
  let part = json!({"type": "object", "properties": {
    "mpn": s("Manufacturer part number"),
    "manufacturer": s("Manufacturer name"),
  }, "required": ["mpn", "manufacturer"], "additionalProperties": false});
  tools.push(Tool {
    name: "parts_info",
    description: "Get live information about manufacturer parts (MPN + manufacturer): \
      lifecycle status (active, nrnd, obsolete, preview), stock availability, unit price \
      (USD) and datasheet URL. Use it to make sure the parts of a project are actually \
      orderable. Query the parts of a project by 'designators' (default: all parts with \
      MPN and manufacturer) or arbitrary 'parts' (e.g. the parts of a device from \
      library_get, before adding it). Cached parts are free, but fetching uncached parts \
      from the internet is rate limited: max. 10 per call and a few dozens per day \
      ('quota_remaining'). So query in batches (e.g. once the devices of a group of \
      parts are chosen, not after every single part) and do not fetch many speculative \
      alternatives. If the quota is exhausted, tell the user instead of working around it.",
    schema: obj(
      vec![
        ("project", project_sel()),
        ("designators", a(s(""), "Parts of the project to query, e.g. ['U1', 'R3']")),
        ("parts", a(part, "Other parts to query (not from a project)")),
        ("quantity", int("Order quantity for the unit price, default 1")),
        (
          "fetch",
          b("Fetch uncached parts from the internet. Default: only if automatic fetching \
            is enabled in the workspace settings. If it is disabled, pass true only when the \
            user explicitly asked for live parts information; false: cached parts only"),
        ),
      ],
      &[],
    ),
    read_only: true,
    handler: parts_info,
  });
}

/// A part to query, with the designators using it.
struct Query {
  mpn: String,
  manufacturer: String,
  designators: Vec<String>,
}

/// The `parts_info` tool.
fn parts_info(ctx: &Ctx, args: &J) -> R<Out> {
  let quantity = args["quantity"].as_i64().unwrap_or(1).max(1);
  let fetch = opt_bool(args, "fetch")?;
  let mut notes = Vec::new();
  let mut queries: Vec<Query> = Vec::new();
  let mut add = |mpn: &str, manufacturer: &str, designator: Option<&str>| {
    let i = match queries
      .iter()
      .position(|q| q.mpn == mpn && q.manufacturer == manufacturer)
    {
      Some(i) => i,
      None => {
        queries.push(Query {
          mpn: mpn.to_string(),
          manufacturer: manufacturer.to_string(),
          designators: Vec::new(),
        });
        queries.len() - 1
      }
    };
    if let Some(d) = designator {
      queries[i].designators.push(d.to_string());
    }
  };

  // Parts of the project.
  let designators: Vec<&str> = util::arr(args, "designators")?
    .iter()
    .filter_map(J::as_str)
    .collect();
  let parts = util::arr(args, "parts")?;
  if !designators.is_empty() || parts.is_empty() {
    let prj = model::project(ctx, args)?;
    let circuit = Circuit::load(ctx, &prj.obj)?;
    let mut comps = Vec::new();
    for d in &designators {
      comps.push(circuit.comp(d)?);
    }
    if designators.is_empty() {
      comps = circuit.comps.iter().collect();
      comps.sort_by(|a, b| {
        super::project::natural_key(&a.name)
          .cmp(&super::project::natural_key(&b.name))
      });
    }
    let mut missing = Vec::new();
    for c in comps {
      match (&c.mpn, &c.manufacturer) {
        (Some(mpn), Some(mfr)) => add(mpn, mfr, Some(&c.name)),
        _ => missing.push(c),
      }
    }
    let missing: Vec<&str> =
      model::without_schematic_only(ctx, &prj.obj, missing)
        .iter()
        .map(|c| c.name.as_str())
        .collect();
    if !missing.is_empty() {
      notes.push(format!(
        "No MPN with manufacturer set (thus not queried): {}. Set them with \
         parts_modify ('mpn', 'manufacturer') or choose a device with parts.",
        missing.join(", ")
      ));
    }
  }

  // Explicitly given parts.
  for p in parts {
    let mpn = p["mpn"].as_str().unwrap_or("").trim();
    let mfr = p["manufacturer"].as_str().unwrap_or("").trim();
    if mpn.is_empty() || mfr.is_empty() {
      bail!("Each part needs a non-empty 'mpn' and 'manufacturer'.");
    }
    add(mpn, mfr, None);
  }
  if queries.is_empty() {
    notes.push("No parts to query.".to_string());
    return Ok(Out::Json(json!({"parts": [], "notes": notes})));
  }

  // Query the cache first, then fetch the missing parts if allowed.
  let rpc_parts: Vec<J> = queries
    .iter()
    .map(|q| json!({"mpn": q.mpn, "manufacturer": q.manufacturer}))
    .collect();
  let mut result = ctx.rpc(
    "~PartInformation/query",
    json!({"parts": rpc_parts, "fetch": false}),
  )?;
  let autofetch = result["autofetch"].as_bool().unwrap_or(false);
  let has_skipped = result["skipped"].as_array().is_some_and(|s| !s.is_empty());
  let mut fetched = false;
  if has_skipped && fetch.unwrap_or(autofetch) {
    result = ctx.rpc(
      "~PartInformation/query",
      json!({"parts": rpc_parts, "fetch": true}),
    )?;
    fetched = true;
  }
  let available = result["available"].as_bool().unwrap_or(false);
  let root = content(&result)?;
  let skipped: Vec<(&str, &str)> = result["skipped"]
    .as_array()
    .into_iter()
    .flatten()
    .map(|p| {
      (
        p["mpn"].as_str().unwrap_or(""),
        p["manufacturer"].as_str().unwrap_or(""),
      )
    })
    .collect();

  // Build the output.
  let mut out = Vec::new();
  let mut not_fetched = 0;
  let mut failed = 0;
  for q in &queries {
    let mut j = json!({"mpn": q.mpn, "manufacturer": q.manufacturer});
    if !q.designators.is_empty() {
      j["designators"] = json!(q.designators);
    }
    let info = root.all("part").find(|p| {
      p.val("mpn") == Some(q.mpn.as_str())
        && p.val("manufacturer") == Some(q.manufacturer.as_str())
    });
    if let Some(info) = info {
      add_info(&mut j, info, quantity);
    } else if skipped.contains(&(q.mpn.as_str(), q.manufacturer.as_str())) {
      j["state"] = json!("not_fetched");
      not_fetched += 1;
    } else {
      j["state"] = json!("failed");
      failed += 1;
    }
    out.push(j);
  }
  if not_fetched > 0 {
    if !fetched && fetch.is_none() && !autofetch {
      notes.push(format!(
        "{not_fetched} part(s) not cached and not fetched, since automatic fetching \
         of live parts information is disabled in the workspace settings. Fetch them \
         with 'fetch': true only if the user explicitly asks for it."
      ));
    } else if fetched {
      notes.push(format!(
        "{not_fetched} part(s) not fetched due to the limit per call or the quota. \
         Query them in another call if needed (within the quota)."
      ));
    } else {
      notes.push(format!("{not_fetched} part(s) not cached and not fetched."));
    }
  }
  if failed > 0 {
    notes.push(if available {
      format!(
        "Fetching {failed} part(s) failed or timed out. Retry later (they are \
         not fetched again if they arrived in the meantime)."
      )
    } else {
      "The parts information service is not available (no API server \
       configured in the workspace settings, or not reachable)."
        .to_string()
    });
  }
  let mut res =
    json!({"parts": out, "quota_remaining": result["quota_remaining"]});
  if quantity > 1 {
    res["quantity"] = json!(quantity);
  }
  if !notes.is_empty() {
    res["notes"] = json!(notes);
  }
  Ok(Out::Json(res))
}

/// Add the information of a `(part ...)` node of the parts cache.
fn add_info(j: &mut J, info: &S, quantity: i64) {
  if info.num("results").unwrap_or(0.0) < 1.0 {
    j["state"] = json!("unknown");
    j["hint"] = json!(
      "Not found by the parts information service, check MPN and manufacturer"
    );
    return;
  }
  j["state"] = json!("ok");
  let mut fields = vec![
    ("status", info.val("status").map(str::to_lowercase)),
    (
      "availability",
      info
        .num("availability")
        .map(|v| availability(v).to_string()),
    ),
    (
      "datasheet",
      info
        .all("resource")
        .next()
        .and_then(|r| r.val("url"))
        .map(str::to_string),
    ),
  ];
  for key in ["product_url", "pricing_url"] {
    fields.push((key, info.val(key).map(str::to_string)));
  }
  for (key, value) in fields {
    if let Some(v) = value.filter(|v| !v.is_empty()) {
      j[key] = json!(v);
    }
  }
  let prices: Vec<(i64, f64)> = info
    .all("price")
    .filter_map(|p| Some((p.num("quantity")? as i64, p.num("price")?)))
    .collect();
  if let Some(price) = unit_price(&prices, quantity) {
    j["unit_price"] = json!(util::round(price));
  }
  if let Some(ts) = info.num("timestamp") {
    let now = std::time::SystemTime::now()
      .duration_since(std::time::UNIX_EPOCH)
      .map_or(0.0, |d| d.as_secs_f64());
    j["age_hours"] = json!(((now - ts) / 3600.0).max(0.0).round());
  }
}

/// Map the availability number of the API to a level (same thresholds as
/// the LibrePCB GUI).
fn availability(value: f64) -> &'static str {
  if value > 5.0 {
    "excellent"
  } else if value > 0.0 {
    "good"
  } else if value > -5.0 {
    "available"
  } else if value > -10.0 {
    "bad"
  } else {
    "not_available"
  }
}

/// The unit price for an order quantity (the price of the largest price
/// break not above the quantity, or the first price break).
fn unit_price(prices: &[(i64, f64)], quantity: i64) -> Option<f64> {
  let mut sorted = prices.to_vec();
  sorted.sort_by_key(|p| p.0);
  let mut price = None;
  for (qty, p) in sorted {
    if quantity >= qty || price.is_none() {
      price = Some(p);
    }
  }
  price
}

#[cfg(test)]
mod tests {
  use super::*;
  use crate::sexpr::parse_one;

  #[test]
  fn test_availability() {
    assert_eq!(availability(6.0), "excellent");
    assert_eq!(availability(5.0), "good");
    assert_eq!(availability(0.0), "available");
    assert_eq!(availability(-5.0), "bad");
    assert_eq!(availability(-10.0), "not_available");
  }

  #[test]
  fn test_unit_price() {
    let prices = [(10, 0.5), (1, 1.0), (100, 0.2)];
    assert_eq!(unit_price(&prices, 1), Some(1.0));
    assert_eq!(unit_price(&prices, 50), Some(0.5));
    assert_eq!(unit_price(&prices, 1000), Some(0.2));
    assert_eq!(unit_price(&[(10, 0.5)], 1), Some(0.5));
    assert_eq!(unit_price(&[], 1), None);
  }

  #[test]
  fn test_add_info() {
    let info = parse_one(
      "(part (mpn \"X1\") (manufacturer \"ACME\") (source \"s\") (timestamp 0) \
       (results 1) (status \"Active\") (availability 3) \
       (product_url \"https://p\") \
       (price (quantity 1) (price 0.1234)) (price (quantity 10) (price 0.1)) \
       (resource (name \"DS\") (media_type \"application/pdf\") (url \"https://d\")))",
    )
    .unwrap();
    let mut j = json!({});
    add_info(&mut j, &info, 1);
    assert_eq!(j["state"], "ok");
    assert_eq!(j["status"], "active");
    assert_eq!(j["availability"], "good");
    assert_eq!(j["unit_price"], 0.123);
    assert_eq!(j["datasheet"], "https://d");
    assert_eq!(j["product_url"], "https://p");
    let unknown = parse_one("(part (mpn \"X\") (results 0))").unwrap();
    let mut j = json!({});
    add_info(&mut j, &unknown, 1);
    assert_eq!(j["state"], "unknown");
  }
}
