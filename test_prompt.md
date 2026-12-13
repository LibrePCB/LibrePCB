Your job is to design a PCB using the LibrePCB MCP. You are working inside the
current directory. Do not access anything outside this directory. Read the
design brief in `brief.md` and get the job done, with all the outcomes saved
into the current directory (except libraries, which will end up the the
LibrePCB workspace automatically - that's fine).

After the work is done, I want to know how well you were able to get the work
done using the MCP tools, what problems you faced, how LibrePCB behaved
unexpectedly, where you hit the MCP tool limitations, and what was unclear to
you. This information will be used later to improve the MCP tools of LibrePCB.
So keep track of those things during your work.

Rules (strict, this is a blind test):
1. No internet. Don't use WebSearch, WebFetch, curl, wget, git, pip or any
   other network access. The only exception is downloading datasheets - if
   LibrePCB returns you the corresponding URLs, feel free to download those
   datasheets if necessary. But do *not* download datasheets from any other
   sources.
2. Stay inside your current directory. Don't read, list or search anything
   outside it: not its parent directories, not other projects, not the LibrePCB
   source code, not ~/.claude. Consider the LibrePCB MCP as a black box.
3. Create and change the design and any library elements only through the MCP
   tools. Don't edit or generate LibrePCB files (.lp, .lpp, .lplib, ...) in any
   other way and don't copy library files around. Reading files in your project
   directory and its output is fine. Scratch files of your own are fine inside
   the current directory.
4. Nobody can answer questions. Make reasonable decisions on your own and write
   them down.
5. If a task can't be done with the tools, do the best approximation that keeps
   the board manufacturable, and document the gap. Don't stop early: finish as
   much as possible, including routing and production data.

When done, return your report as your final message and write it to a new file
`report.md`. Use these sections:
1. Summary: what was achieved, what not, and the final ERC, DRC and unrouted status.
2. Task compliance table: every task step from the brief (1.1 to 1.3, 2.1 to 2.6, 3.1 to 3.6, 4) marked met / partly / not met, with a reason.
3. Placement and routing approach.
4. Tool gaps: what you needed but the tools couldn't do. For each: what you tried, what was missing (tool, parameter, feature) and the impact.
5. Workarounds you used and their downsides.
6. Bugs or confusing tool behaviour, with the exact call and response.
7. Suggestions to improve the tools, ranked by impact.

LibrePCB is up and running, you can start.
