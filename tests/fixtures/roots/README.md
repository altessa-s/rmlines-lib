# Independent text roots

Pages with several RootText blocks (0x07) that share no character IDs and
no links. Each was built with rmlines' writer and internal encoders. Each
was then opened on a Paper Pro Move, firmware 3.30.0.120, on 2026-12-20.
The writer's own root is "SHOWN" at (1,20). Every other record has
`right` = none.

| Page | Extra roots, file order after the writer's root unless noted | Tablet shows |
|---|---|---|
| a | "EARLIER " (1,5000), written before the writer's root | `SHOWNEARLIER ` |
| b | "EARLIER " (1,2), written before the writer's root | `EARLIER SHOWN` |
| c | "EARLIER " (1,5000) | `SHOWNEARLIER ` |
| d1 | X: "X1 " (1,3000), "X2 " (1,100), "X3 " (1,5000), each left of the previous; Y: "Y " (1,2000) | `SHOWNY X1 X3 ` |
| d2 | as d1, "Y " at (1,4000) | `SHOWNX1 Y X3 ` |
| e1 | "A1 " (1,5000), "A2 " (2,5000); author 2 not in AuthorIds | `A2 SHOWNA1 ` |
| e2 | as e1, A2's root first | `A2 SHOWNA1 ` |
| e3 | "A1 " (1,5000), "A2 " (2,30); author 2's UUID `ee…ee` sorts above author 1's | `SHOWNA1 A2 ` |
| e4 | as e3, author 2's UUID `11…11` sorts below | `A2 SHOWNA1 ` |
| f | X: "X1 " (1,3000), "X2 " (1,3500), "X3 " (1,5000) linked; Y: "Y " (1,4000) | `SHOWNX1 X2 X3 Y ` |

These pages show the following rules:

- The records of all the roots read as one sequence.
- A chain of records linked by `left` stays together.
- Chain starts are ordered by their author's UUID first, and an author
  missing from AuthorIds comes first. Records of the same author are then
  ordered by counter.
- A record whose counter is below its left neighbour's is dropped. A record
  left of a dropped one starts a chain of its own.

The generators are `two_roots_page.c` and `multi_roots_page.c`. They are kept
outside the repository.
