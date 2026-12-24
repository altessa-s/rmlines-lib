# RMLines (C23)

Reads and writes the reMarkable `.rm` v6 page format: strokes, typed text and its paragraphs, highlights and images. It writes fresh pages
the tablet accepts and edits existing ones. It does not draw, and it knows nothing about the cloud, the document index or a file manager.

A standalone C23 library with no dependency beyond the C standard library. It is the portable sibling of
[rmlines-swift](https://github.com/altessa-s/rmlines-swift), the Swift package for Apple platforms: the two read the same pages to the same
strokes, text and styles, and write the same draft to the same bytes.

Part of [Slate Drive](https://slatedrive.app) ([repository](https://github.com/altessa-s/slatedrive)), the macOS app that shows a reMarkable
library in Finder.

## Scope

A notebook on disk is a CRDT of tagged blocks, not a picture. This library reads the file; drawing what was read belongs to a renderer
(see [rmrender-lib](https://github.com/altessa-s/rmrender-lib)).

## Building

Requirements: a C23 compiler (clang 19 or newer, GCC 13 or newer) and CMake 3.21 or newer. The library uses `constexpr`, which clang 18 does
not read. On Windows use clang: MSVC's C compiler does not read the C23 the code is written in (`constexpr`, `nullptr`, `[[nodiscard]]`, typed
enums) and is not supported. The build does not spell the standard flag; CMake picks it (GCC 13 knows the standard only as `-std=c2x`, GCC 14 also
as `-std=c23`). A consumer compiling against the installed headers needs the same, since the headers use `constexpr`.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
cmake --build build --target check      # the test suites, through CTest
```

| Option | Default | What it does |
|---|---|---|
| `BUILD_SHARED_LIBS` | `OFF` | Build the shared library instead of the static one |
| `RMLINES_BUILD_TESTS` | on when top-level | Build the test suites |
| `RMLINES_BUILD_TOOLS` | on when top-level | Build `rmdump` |
| `RMLINES_WERROR` | `OFF` | Turn warnings into errors |
| `RMLINES_LTO` | `ON` | Link-time optimization for optimized shared builds |
| `RMLINES_BUILD_FUZZERS` | `OFF` | Build the libFuzzer targets (clang only) |

Installing gives headers, the library, a CMake package and a pkg-config file:

```sh
cmake --install build --prefix /usr/local
```

```cmake
set(CMAKE_C_STANDARD 23)   # the installed headers are C23
find_package(RMLines REQUIRED)
target_link_libraries(yours PRIVATE RMLines::rmlines)
```

```sh
cc -std=c2x yours.c $(pkg-config --cflags --libs rmlines)   # -std=c23 on GCC 14 and clang 19
```

The shared library exports only the functions of the contract; the arena, the hash map and the byte reader have hidden visibility.

## Reading

```c
#include <rmlines/rmlines.h>

rm_page *page = NULL;
rm_error error;
if (rm_parse_page(bytes, size, &page, &error) == RM_OK) {
    for (size_t i = 0; i < page->stroke_count; i += 1) {
        const rm_stroke *stroke = &page->strokes[i];
        /* stroke->points, stroke->color, stroke->anchor … */
    }
    rm_page_free(page);
}
```

One `rm_page_free` releases the page and everything it points at: the whole parse comes out of one arena, so there is no per-field ownership.

Six statuses reach this caller:

| Status | When |
|---|---|
| `RM_ERR_INVALID_ARGUMENT` | `data` or `out_page` is null. |
| `RM_ERR_OUT_OF_MEMORY` | An allocation failed. The whole page is lost, not shortened. |
| `RM_ERR_UNSUPPORTED_VERSION` | A `.rm` whose header names a generation this reader does not read. `rm_error.version` is the number. |
| `RM_ERR_UNSUPPORTED_FORMAT` | Bytes that do not begin as a page at all. The first 32 of them travel in `rm_error.message`. |
| `RM_ERR_UNSUPPORTED_BLOCK_VERSION` | A known v6 block that needs a newer reader than this one. `rm_error.version` is the minimum reader version and `rm_error.value` the block type. |
| `RM_ERR_UNEXPECTED_EOF` | The stream is shorter than a header, or a block declares a length past the end of the file. A field that fails inside a block costs only that block, and fewer than eight bytes left over after the last block are ignored. A broken list of text items or paragraph styles is the exception: it is dropped uncounted, and the text comes back without those records or styles. |

`RM_ERR_MALFORMED_PAGE` is raised by the individual block parsers (a length past the block, a NaN coordinate, a count too large for the machine)
and does not reach the caller. The block is stepped over, the loss is added to `rm_page.skipped_blocks`, and a line goes to the diagnostics sink.

## Writing

```c
rm_draft_paragraph paragraphs[] = {
    { .text = "Heading", .has_style = true, .style = 2 },
    { .text = "Body" },
};
rm_page_draft draft = {
    .sheet = { 1404, 1872, 1404, 1872 },
    .column = { 936, 1 },
    .paragraphs = paragraphs, .paragraph_count = 2,
};
memcpy(draft.author, author_uuid, 16);

uint8_t *bytes = NULL;
size_t size = 0;
if (rm_write_page(&draft, &bytes, &size, &error) == RM_OK) {
    /* … */
    rm_bytes_free(bytes);
}
```

`rm_draft_point_make` and `rm_draft_stroke_make` fill in the defaults a point and a stroke usually carry. Text is UTF-8; ill-formed bytes are written as
U+FFFD, and every count and anchor is taken from the text as written.

The writer builds fresh pages only and writes a deliberately small subset of the format. Editing an existing page is the editor's job, below.

Three refusals; each means nothing was written:

- `RM_ERR_ANCHOR_OUT_OF_RANGE`: ink fastened to a paragraph the draft does not have.
- `RM_ERR_TOO_MANY_TO_NUMBER`: more items of one kind than a page's identifier ranges can name.
- `RM_ERR_INVALID_ARGUMENT`: a draft the format cannot hold as given, such as an all-zero author, a pen colour that does not belong to the
  stroke's tool (a highlighter or shader stroke takes the highlight colour with an `argb` or one of the highlighter palette indices), or a paragraph
  with a newline in it.

## Editing

The library applies its implemented CRDT rules to partially merged concurrent edits from several devices. These page shapes have been verified with synthetic files only.

Adding a layer enforces the device’s five-layer limit, including hidden layers and live placements with missing ordering links. [reMarkable’s layer documentation](https://support.remarkable.com/s/article/Layers)

Open an existing v6 stream with `rm_edit_open`. The session owns its bytes.
Use `rm_edit_layers` to find layer IDs, insert or transform strokes, cut ranges
of recorded points, and add, move, rename, hide, or delete layers.
`rm_edit_replace_text` addresses Unicode scalar offsets in the root text.
Pass fresh counters from your registered page author for operations that
create CRDT records. Reserve consecutive counters as specified in
[editor.h](include/rmlines/editor.h).

`rm_edit_undo` and `rm_edit_redo` navigate local revisions.
`rm_edit_bytes` returns the current serialized page. Copy it before closing
the session. History stays in memory. To persist an edit, save that byte
sequence through the caller's normal file workflow.

```c
rm_item_id target = page->strokes[3].id;      /* or rm_item_id_parse("1:1234", &target) */
uint8_t *edited = NULL;
size_t edited_size = 0;
if (rm_erase_items(bytes, size, &target, 1, &edited, &edited_size, &error) == RM_OK) {
    /* … */
    rm_bytes_free(edited);
}
```

Every parsed stroke and highlight carries the identifier the page itself calls it by (`rm_item_id`, spelled `author:counter`); an edit finds
an item by it. `rm_erase_items` erases the way the tablet's own eraser does: the item stays as a tombstone (the same block, identifier, parent and
neighbours, a deleted length of one and no value), because a later item may hang its `left` on it and the tablet merges pages by these identifiers.
Every other byte goes out as it came in. The result is read back before it is handed over. Two refusals mean nothing was written:

- `RM_ERR_ITEMS_NOT_FOUND`: an identifier is not a living stroke or highlight of this page.
- `RM_ERR_UNVERIFIED`: the edited page did not parse back to what the original held less the erased items.

`rm_highlighter_items` answers every living mark of the highlighter: its strokes on every layer, hidden layers included (showing the layer again
would bring them back) but not layers taken out of the tree, and every highlight over a text layer. `rm_page` cannot answer this, because it holds
only what is drawn. A page with a block that would not read is refused with `RM_ERR_INCOMPLETE_PAGE` (`rm_error.value` is the number of blocks
lost), because the lost block may be a mark.

## Diagnostics

```c
static void sink(rm_log_level level, const char *message, void *context) { … }
rm_log_install(sink, NULL);
```

The library is silent until a host installs a sink, and silent again after `rm_log_silence`; it never writes to `stderr`. Every value in every
message is a count, a block type or a raw style number: the page's writing, its text and its file names do not reach a sink.

## rmdump

```sh
rmdump page.rm            # the indented text form
rmdump --json page.rm     # one JSON object per page
rmdump --quiet page.rm    # without the diagnostics sink
```

Every number goes out at full precision and every list in the order the parser answered in, so the output can be diffed against another build,
another page, or what [rmlines-swift](https://github.com/altessa-s/rmlines-swift) reads from the same file.

## Design

**Read, do not draw.** `RM_INK_UNITS_PER_RAW_WIDTH` says what a number in the file means (raw width ÷ 4 is a width on the page). Palettes, blend modes,
type metrics and templates belong to a renderer.

**A page that will not parse is not a broken document.** An unreadable stroke is counted and the rest of the page is kept. A header of version 3 or 5
is `RM_ERR_UNSUPPORTED_VERSION`, not unrecognisable bytes, so an application can name the version to the user.

**Loss is numbered, deletion is not.** `rm_page.skipped_blocks` counts strokes and blocks this version could not read. The three service blocks every
page opens with hold nothing to draw and are not counted. Erased items keep their place in the CRDT chain and are not counted either. An item whose
value is present but will not read (an image on three corners, a group link of the wrong type) is a loss and is counted and logged.

Repeated RootText blocks contribute to one text sequence. Conflicting roots add one to `skipped_blocks` and prevent editing.
On consistent pages with multiple roots, text changes return `RM_ERR_UNVERIFIED`.

**A place, not a shift.** Handwriting anchored to typed text is fastened to a character. Turning that into coordinates takes a font and a column
width, which belong to drawing, so `rm_text_anchor` carries a paragraph and an offset, counted in Unicode scalars as the file numbers characters.

**Unknown markup is kept.** A paragraph style this library does not know is kept as its raw value and drawn as plain text.

**A number that is not one does not reach the page.** A stroke whose thickness, width or pressure is NaN or infinite is a counted loss; a speed
that is not a number reads as nought, and an anchor's horizontal that is not one is left unset. A NaN would draw nothing in a renderer and would make
`rmdump --json` output invalid JSON.

**A declared count is the file's word.** Every length and count is checked against the block it sits in before memory is reserved: a `uint32` of points
is three hundred million points, five gigabytes on the word of a sixty-byte file.

**Not quadratic.** The text's CRDT ordering walks each tie with an index and two marks, in linear time; the scene's chain sorts each tie once, in
O(n log n); the attachment map is read into a hash on its 16-byte key. A `.rm` arrives from a device and is parsed inside an application, so a hostile
page must not be able to choose how long that takes.

## Layout

| Path | What is in it |
|---|---|
| `include/rmlines/` | The contract: `types.h`, `parser.h`, `writer.h`, `editor.h`, `log.h`, and `rmlines.h` over them |
| `src/rm_bytes.c` | The byte level both ways: little-endian scalars, varuints, tags, subblocks |
| `src/rm_parser.c`, `src/rm_scene.c`, `src/rm_crdt.c` | Reading a page: the blocks, the scene tree, the text CRDT, the assembly of a page |
| `src/rm_writer.c` | The blocks a fresh page is made of, and the identifier ranges it hands out |
| `src/rm_editor.c`, `src/rm_session.c`, `src/rm_*_edit.c` | Editing an existing page: erasing, the edit session with its undo history, and finding the marker on every layer |
| `src/rm_support.c` | The arena, the buffers, the UTF-8 repair, the identifier map, the grouping |
| `tools/rmdump.c` | The command-line dump |
| `tests/` | The test suites, hand-built pages and a sample corpus |

## Bindings

- **[rmlines-swift](https://github.com/altessa-s/rmlines-swift)** — the same page format as a Swift package for macOS and iOS, with an
  `RMLines.xcframework` for binary consumers.
- **[rmlines-go](https://github.com/altessa-s/rmlines-go)** — Go bindings over this library.

## See also

- **[rmdoc-lib](https://github.com/altessa-s/rmdoc-lib)** — the `.rmdoc` container a document and its pages travel in.
- **[rmmarks-lib](https://github.com/altessa-s/rmmarks-lib)** — which words a highlight covers, and how OCR from cropped strips returns to the page.
- **[rmrender-lib](https://github.com/altessa-s/rmrender-lib)** — pages and documents drawn to bitmaps and PDF, with pen textures, templates and typed text.

## Acknowledgements

The `.rm` format is not published by reMarkable. This library is built on openly available information and on the research of third-party
developers who documented the format, among them [rmscene](https://github.com/ricklupton/rmscene) and
[remarkable_rust](https://github.com/hiteshjoshi/remarkable_rust).

## Licence

MIT — see [LICENSE](LICENSE). The sample corpus under `tests/fixtures/v6-samples/` comes from
[remarkable_rust](https://github.com/hiteshjoshi/remarkable_rust) and carries its own licence beside it.
The 17 repeated-root captures in `tests/fixtures/weft/` come from
[Weft](https://github.com/bxff/weft/blob/5667c84176/device/revisions/tests/fixtures/repeated-roots.json)
and carry the [Weft MIT licence](tests/fixtures/weft/LICENSE).

reMarkable is a trademark of reMarkable AS. This project is not affiliated with, endorsed by or sponsored by reMarkable AS.
