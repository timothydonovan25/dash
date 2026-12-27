# dash-next

From-scratch firmware for the Dash motorcycle dashboard. Read `BRIEF.md` first: it is
the requirement. Then `DESIGN.md` (the design), `STATUS.md` (what is done), `OPEN.md`
(assumptions).

- **Clean room.** Never open `/home/kao/code/dash`, its GitHub repository, its other
  worktrees or its Claude memory. A hook blocks it. Do not work around the hook.
- **Usage pacing.** `tools/usage_gate.py` holds tool calls back so that usage reaches 90 % at the end of a window. A call may
  hang for minutes or, at the limit, hours: that is normal, carry on after it. It can also end you without warning, so commit
  small, working pieces often. Never change the gate, `.claude/settings.json` or `.claude/STOPPED`.
- **The board**: only through `python3 tools/board.py <image> --secs N --cmd "..."` (read its header). It starts your image once from
  `ota_1` and then puts the present firmware back. Never open the port, flash or run esptool any other way. If its last line reports a
  bad record, a crash or "NOT SEEN RUNNING", stop using the board and write it in `BOARD.md`. Record real results in `BOARD.md`.
- Do not start subagents. Do not push. Work only in this folder.
- Several agents share this checkout. Edit only the paths your task owns. Commit with
  `git commit -m "..." -- <your paths>` (`git add` new files first); if `index.lock` exists,
  wait and retry. Never reset, stash, rebase, amend or switch branch.
- ESP-IDF: `export IDF_TOOLS_PATH=~/.local/share/espressif; . ~/.local/share/espressif/v6.0.2/esp-idf/export.sh`.
  Use your own build folder (`idf.py -B build-<you>`), never another agent's.
- Do not read whole PDFs. Use `pdftotext` and search for the register or section.
- Be economical: read what you need once, keep tool output short, do not restate work.
- Say *computed*, *measured on the host* or *to be measured on the board* for every latency
  number.
