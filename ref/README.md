# ref/

Read-only reference checkouts. Everything here except this file is git-ignored.

## WoodyRE

```
git clone https://github.com/jjmhalew/WoodyRE.git ref/WoodyRE
git -C ref/WoodyRE checkout 84797a2
```

Pinned to `84797a2` (2026-11-14), the commit the ROADMAP assessment was made against. Move the pin on purpose, and note
the new commit here.

When you copy or adapt a file from WoodyRE, start the new file with:

```
/* Derived from WoodyRE <path> @ <commit> (GPL-3.0-or-later, https://github.com/jjmhalew/WoodyRE).
 * SPDX-License-Identifier: GPL-3.0-or-later */
```

(`#` comments in Python.) Docs and format findings may be used freely (the WoodyRE owner's reply in issue #6), but credit
them in the doc's header anyway.
