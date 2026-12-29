//! A fast, approximate clearance check of new copper (traces and vias of
//! `board_route`) against the existing copper, holes and the board outline.
//!
//! This avoids running LibrePCB's DRC after every routing step (which can
//! take many seconds on big boards). It only checks the new items, with
//! the minimum clearances of the board's DRC settings. Planes are ignored
//! (they are rebuilt around traces), arcs are approximated by their chords.

/// A point in mm.
pub type P = [f64; 2];

/// Tolerance for floating point comparisons (mm).
const EPS: f64 = 1e-4;

/// The shape of a copper item.
#[derive(Clone, Debug)]
pub enum Shape {
  /// A straight trace (or outline edge with width 0).
  Seg { a: P, b: P, width: f64 },
  /// A via or round hole.
  Circle { center: P, diameter: f64 },
  /// A closed polygon (pad outline).
  Poly(Vec<P>),
}

/// A copper item.
#[derive(Clone, Debug)]
pub struct Copper {
  /// The shape.
  pub shape: Shape,
  /// The copper layer, or `None` for all layers (vias).
  pub layer: Option<String>,
  /// The net UUID (`None` for unconnected copper).
  pub net: Option<String>,
  /// A description for messages, e.g. "pad R1.2".
  pub label: String,
}

/// Minimum clearances (mm) from the DRC settings.
pub struct Rules {
  /// Copper to copper of other nets.
  pub copper: f64,
  /// Copper to board outline.
  pub board: f64,
  /// Copper to non-plated holes.
  pub npth: f64,
}

/// Check new copper items against obstacles (copper of other nets),
/// non-plated holes (center, diameter) and outline polygons. Returns the
/// violations as messages, with the net name lookup `net_name`.
pub fn check(
  new: &[Copper],
  obstacles: &[Copper],
  holes: &[(P, f64)],
  outlines: &[Vec<P>],
  rules: &Rules,
  net_name: &dyn Fn(Option<&str>) -> String,
) -> Vec<String> {
  let mut out = Vec::new();
  let mut report = |n: &Copper, what: String, d: f64, min: f64| {
    out.push(format!(
      "{} ({}{}): {:.3} mm to {what} (min. {min} mm)",
      n.label,
      net_name(n.net.as_deref()),
      n.layer
        .as_deref()
        .map(|l| format!(", {l}"))
        .unwrap_or_default(),
      d.max(0.0),
    ));
  };
  for (i, n) in new.iter().enumerate() {
    // Other copper, including new items of other nets.
    let others = obstacles.iter().chain(new[i + 1..].iter());
    for o in others {
      if o.net.is_some() && o.net == n.net {
        continue;
      }
      if let (Some(a), Some(b)) = (&n.layer, &o.layer) {
        if a != b {
          continue;
        }
      }
      let d = distance(&n.shape, &o.shape);
      if d < rules.copper - EPS {
        report(
          n,
          format!("{} ({})", o.label, net_name(o.net.as_deref())),
          d,
          rules.copper,
        );
      }
    }
    for (center, diameter) in holes {
      let hole = Shape::Circle {
        center: *center,
        diameter: *diameter,
      };
      let d = distance(&n.shape, &hole);
      if d < rules.npth - EPS {
        report(
          n,
          format!("hole at [{:.2}, {:.2}]", center[0], center[1]),
          d,
          rules.npth,
        );
      }
    }
    let d = outlines
      .iter()
      .flat_map(|o| edges(o))
      .map(|(a, b)| distance(&n.shape, &Shape::Seg { a, b, width: 0.0 }))
      .fold(f64::MAX, f64::min);
    let inside = outlines.iter().any(|o| inside_poly(anchor(&n.shape), o));
    if !outlines.is_empty() && (!inside || d < rules.board - EPS) {
      let d = if inside { d } else { 0.0 };
      report(n, "the board outline".into(), d, rules.board);
    }
  }
  out
}

/// A point of a shape (to check whether it is inside the outline).
fn anchor(s: &Shape) -> P {
  match s {
    Shape::Seg { a, .. } => *a,
    Shape::Circle { center, .. } => *center,
    Shape::Poly(p) => p.first().copied().unwrap_or([0.0, 0.0]),
  }
}

/// Edge-to-edge distance of two shapes (0 if they overlap).
pub fn distance(a: &Shape, b: &Shape) -> f64 {
  use Shape::*;
  let d = match (a, b) {
    (
      Seg { a, b, width: w1 },
      Seg {
        a: c,
        b: d,
        width: w2,
      },
    ) => seg_seg(*a, *b, *c, *d) - w1 / 2.0 - w2 / 2.0,
    (Seg { a, b, width }, Circle { center, diameter })
    | (Circle { center, diameter }, Seg { a, b, width }) => {
      point_seg(*center, *a, *b) - width / 2.0 - diameter / 2.0
    }
    (Seg { a, b, width }, Poly(p)) | (Poly(p), Seg { a, b, width }) => {
      seg_poly(*a, *b, p) - width / 2.0
    }
    (Circle { center, diameter }, Poly(p))
    | (Poly(p), Circle { center, diameter }) => {
      seg_poly(*center, *center, p) - diameter / 2.0
    }
    (
      Circle {
        center: c1,
        diameter: d1,
      },
      Circle {
        center: c2,
        diameter: d2,
      },
    ) => dist(*c1, *c2) - d1 / 2.0 - d2 / 2.0,
    (Poly(p), Poly(q)) => {
      // Not needed for new items, approximate by the vertices.
      p.iter()
        .map(|v| seg_poly(*v, *v, q))
        .chain(q.iter().map(|v| seg_poly(*v, *v, p)))
        .fold(f64::MAX, f64::min)
    }
  };
  d.max(0.0)
}

/// The edges of a polygon (closed implicitly).
fn edges(p: &[P]) -> Vec<(P, P)> {
  (0..p.len()).map(|i| (p[i], p[(i + 1) % p.len()])).collect()
}

/// Distance of two points.
pub fn dist(a: P, b: P) -> f64 {
  ((a[0] - b[0]).powi(2) + (a[1] - b[1]).powi(2)).sqrt()
}

/// Distance of a point to a segment.
pub fn point_seg(p: P, a: P, b: P) -> f64 {
  let (dx, dy) = (b[0] - a[0], b[1] - a[1]);
  let len2 = dx * dx + dy * dy;
  if len2 == 0.0 {
    return dist(p, a);
  }
  let t = (((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / len2).clamp(0.0, 1.0);
  dist(p, [a[0] + t * dx, a[1] + t * dy])
}

/// Cross product of (b - a) and (c - a).
fn cross(a: P, b: P, c: P) -> f64 {
  (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
}

/// Whether two segments intersect (proper or touching).
fn intersect(a: P, b: P, c: P, d: P) -> bool {
  let (d1, d2) = (cross(c, d, a), cross(c, d, b));
  let (d3, d4) = (cross(a, b, c), cross(a, b, d));
  ((d1 > 0.0 && d2 < 0.0) || (d1 < 0.0 && d2 > 0.0))
    && ((d3 > 0.0 && d4 < 0.0) || (d3 < 0.0 && d4 > 0.0))
}

/// Distance of two segments.
fn seg_seg(a: P, b: P, c: P, d: P) -> f64 {
  if intersect(a, b, c, d) {
    return 0.0;
  }
  point_seg(a, c, d)
    .min(point_seg(b, c, d))
    .min(point_seg(c, a, b))
    .min(point_seg(d, a, b))
}

/// Whether a point is inside a polygon.
fn inside_poly(p: P, poly: &[P]) -> bool {
  let mut inside = false;
  for (a, b) in edges(poly) {
    if (a[1] > p[1]) != (b[1] > p[1])
      && p[0] < (b[0] - a[0]) * (p[1] - a[1]) / (b[1] - a[1]) + a[0]
    {
      inside = !inside;
    }
  }
  inside
}

/// Distance of a segment to a polygon area (0 if inside or crossing).
fn seg_poly(a: P, b: P, poly: &[P]) -> f64 {
  if poly.is_empty() {
    return f64::MAX;
  }
  if inside_poly(a, poly) || inside_poly(b, poly) {
    return 0.0;
  }
  edges(poly)
    .into_iter()
    .map(|(c, d)| seg_seg(a, b, c, d))
    .fold(f64::MAX, f64::min)
}

#[cfg(test)]
mod tests {
  use super::*;

  fn square(x: f64, y: f64, s: f64) -> Shape {
    Shape::Poly(vec![[x, y], [x + s, y], [x + s, y + s], [x, y + s]])
  }

  #[test]
  fn test_distance() {
    let t = Shape::Seg {
      a: [0.0, 0.0],
      b: [10.0, 0.0],
      width: 0.2,
    };
    assert!((distance(&t, &square(2.0, 1.0, 1.0)) - 0.9).abs() < 1e-9);
    assert_eq!(distance(&t, &square(2.0, -0.5, 1.0)), 0.0);
    let v = Shape::Circle {
      center: [5.0, 2.0],
      diameter: 1.0,
    };
    assert!((distance(&t, &v) - 1.4).abs() < 1e-9);
    let t2 = Shape::Seg {
      a: [5.0, -5.0],
      b: [5.0, 5.0],
      width: 0.2,
    };
    assert_eq!(distance(&t, &t2), 0.0);
  }

  #[test]
  fn test_check() {
    let rules = Rules {
      copper: 0.2,
      board: 0.3,
      npth: 0.25,
    };
    let new = vec![Copper {
      shape: Shape::Seg {
        a: [1.0, 1.0],
        b: [9.0, 1.0],
        width: 0.2,
      },
      layer: Some("top_cu".into()),
      net: Some("A".into()),
      label: "trace 1".into(),
    }];
    let obstacles = vec![
      Copper {
        shape: square(4.0, 1.15, 1.0),
        layer: Some("top_cu".into()),
        net: Some("B".into()),
        label: "pad U1.1".into(),
      },
      Copper {
        shape: square(6.0, 1.15, 1.0),
        layer: Some("bot_cu".into()),
        net: Some("B".into()),
        label: "pad U1.2".into(),
      },
      Copper {
        shape: square(8.0, 0.5, 1.0),
        layer: Some("top_cu".into()),
        net: Some("A".into()),
        label: "pad U1.3".into(),
      },
    ];
    let outline =
      vec![vec![[0.0, 0.0], [10.0, 0.0], [10.0, 10.0], [0.0, 10.0]]];
    let msgs = check(
      &new,
      &obstacles,
      &[([5.0, 1.8], 1.0)],
      &outline,
      &rules,
      &|n| n.unwrap_or("-").to_string(),
    );
    assert_eq!(msgs.len(), 2, "{msgs:?}");
    assert!(msgs[0].contains("pad U1.1"));
    assert!(msgs[1].contains("hole"));
    // Outside the outline.
    let msgs = check(
      &new,
      &[],
      &[],
      &[vec![[2.0, 0.0], [10.0, 0.0], [10.0, 10.0], [2.0, 10.0]]],
      &rules,
      &|_| String::new(),
    );
    assert_eq!(msgs.len(), 1, "{msgs:?}");
  }
}
