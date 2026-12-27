# dash-next

From-scratch firmware for the Dash motorcycle dashboard. Read `BRIEF.md` first: it is
the requirement. Then `DESIGN.md` (the design), `STATUS.md` (what is done), `OPEN.md`
(assumptions).

- **Clean room.** Never open `/home/kao/code/dash`, its GitHub repository, its other
  worktrees or its Claude memory. A hook blocks it. Do not work around the hook.
- **Usage limit.** `tools/usage_gate.py` slows you from 65 % and stops you at 82 %, without
  warning and in the middle of anything. So commit small, working pieces often. Never remove
  `.claude/STOPPED`, and never change the gate or `.claude/settings.json`.
- Do not start subagents. Do not push, flash or use a serial port. Work only in this folder.
- Several agents share this checkout. Edit only the paths your task owns. Commit with
  `git commit -m "..." -- <your paths>` (`git add` new files first); if `index.lock` exists,
  wait and retry. Never reset, stash, rebase, amend or switch branch.
- ESP-IDF: `export IDF_TOOLS_PATH=~/.local/share/espressif; . ~/.local/share/espressif/v6.0.2/esp-idf/export.sh`.
  Use your own build folder (`idf.py -B build-<you>`), never another agent's.
- Do not read whole PDFs. Use `pdftotext` and search for the register or section.
- Be economical: read what you need once, keep tool output short, do not restate work.
- Say *computed*, *measured on the host* or *to be measured on the board* for every latency
  number. Only the coordinator uses the board; see "The connected board" in `BRIEF.md`.
