/* Copyright 2026 ALTESSA SOLUTIONS INC.
 * Use of this source code is governed by an MIT-style license that can be
 * found in the LICENSE file. */

/* What the library read out of a page, printed.
 *
 * Every number goes out at full precision and every list in the order the
 * parser answered in, because the point of this tool is to be diffed: against
 * another build, against another page, against another reader of the same
 * format. A dump that rounds or reorders proves nothing. */

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rmlines/rmlines.h"

/* The command's help text, to stdout for `--help` and stderr for a usage
 * error. */
static void usage(FILE* to) {
  fprintf(to,
          "usage: rmdump [--json] [--quiet] <page.rm> [more.rm ...]\n"
          "\n"
          "  --json   print JSON instead of the indented text form\n"
          "  --quiet  do not install a diagnostics sink\n"
          "\n"
          "Reads reMarkable .rm v6 pages and prints what was parsed.\n");
}

/* The diagnostics sink installed unless `--quiet`: every line to stderr,
 * tagged with its level. */
static void sink(rm_log_level level, const char* message, void* context) {
  (void)context;
  fprintf(stderr, "[%s] %s\n", level == RM_LOG_ERROR ? "error" : "debug",
          message);
}

/* The tool's name as the dump spells it, "unknown" for a value this reader
 * does not know. */
static const char* tool_name(rm_pen_tool tool) {
  switch (tool) {
    case RM_TOOL_UNKNOWN:
      return "unknown";
    case RM_TOOL_PAINTBRUSH_1:
      return "paintbrush1";
    case RM_TOOL_PENCIL_1:
      return "pencil1";
    case RM_TOOL_BALLPOINT_1:
      return "ballpoint1";
    case RM_TOOL_MARKER_1:
      return "marker1";
    case RM_TOOL_FINELINER_1:
      return "fineliner1";
    case RM_TOOL_HIGHLIGHTER_1:
      return "highlighter1";
    case RM_TOOL_ERASER:
      return "eraser";
    case RM_TOOL_MECHANICAL_PENCIL_1:
      return "mechanicalPencil1";
    case RM_TOOL_ERASER_AREA:
      return "eraserArea";
    case RM_TOOL_PAINTBRUSH_2:
      return "paintbrush2";
    case RM_TOOL_MECHANICAL_PENCIL_2:
      return "mechanicalPencil2";
    case RM_TOOL_PENCIL_2:
      return "pencil2";
    case RM_TOOL_BALLPOINT_2:
      return "ballpoint2";
    case RM_TOOL_MARKER_2:
      return "marker2";
    case RM_TOOL_FINELINER_2:
      return "fineliner2";
    case RM_TOOL_HIGHLIGHTER_2:
      return "highlighter2";
    case RM_TOOL_CALIGRAPHY:
      return "caligraphy";
    case RM_TOOL_MASKED_ERASER:
      return "maskedEraser";
    case RM_TOOL_SHADER:
      return "shader";
  }

  return "unknown";
}

/* Returns the length of the UTF-8 sequence a lead byte begins, or 0 for a byte
 * that cannot lead one. */
static int utf8_lead_len(unsigned char byte) {
  if (byte < 0x80u) return 1;
  if (byte >= 0xC2u && byte <= 0xDFu) return 2;
  if (byte >= 0xE0u && byte <= 0xEFu) return 3;
  if (byte >= 0xF0u && byte <= 0xF4u) return 4;

  return 0;
}

/* True when byte may sit at position pos of the sequence begun by lead,
 * excluding overlong forms, surrogates and values past U+10FFFF. */
static bool utf8_cont_ok(unsigned char lead, int pos, unsigned char byte) {
  unsigned char low = 0x80u;
  unsigned char high = 0xBFu;

  if (pos == 1) {
    if (lead == 0xE0u)
      low = 0xA0u;
    else if (lead == 0xEDu)
      high = 0x9Fu;
    else if (lead == 0xF0u)
      low = 0x90u;
    else if (lead == 0xF4u)
      high = 0x8Fu;
  }

  return byte >= low && byte <= high;
}

/* Returns the length of the valid sequence or maximal ill-formed subpart at
 * offset and sets out_valid. */
static size_t utf8_next_subpart(const char* bytes, size_t len, size_t offset,
                                bool* out_valid) {
  unsigned char b = (unsigned char)bytes[offset];
  int wanted = utf8_lead_len(b);

  if (wanted == 0) {
    *out_valid = false;
    return 1;
  }

  size_t taken = 1;

  while (taken < (size_t)wanted) {
    if (offset + taken >= len ||
        !utf8_cont_ok(b, (int)taken, (unsigned char)bytes[offset + taken])) {
      *out_valid = false;
      return taken;
    }

    taken += 1;
  }

  *out_valid = true;
  return taken;
}

/* The text of a page reaches a terminal and a JSON reader alike, and neither
 * wants a raw control byte. Escaped the way JSON spells it, in both forms, so
 * that the two dumps differ only in their punctuation. */
static void print_escaped(FILE* to, rm_str text) {
  size_t i = 0;

  while (i < text.length) {
    unsigned char byte = (unsigned char)text.bytes[i];

    if (byte < 0x80u) {
      switch (byte) {
        case '"':
          fputs("\\\"", to);
          break;
        case '\\':
          fputs("\\\\", to);
          break;
        case '\n':
          fputs("\\n", to);
          break;
        case '\r':
          fputs("\\r", to);
          break;
        case '\t':
          fputs("\\t", to);
          break;
        default:
          if (byte < 0x20u)
            fprintf(to, "\\u%04x", byte);
          else
            fputc((int)byte, to);
      }

      i += 1;
      continue;
    }

    bool valid = false;
    size_t step = utf8_next_subpart(text.bytes, text.length, i, &valid);

    if (valid)
      fwrite(text.bytes + i, 1, step, to);
    else
      fputs("\xEF\xBF\xBD", to);

    i += step;
  }
}

/* Prints the anchor as a JSON member, or null when there is none. */
static void print_anchor_json(bool has_anchor, const rm_text_anchor* anchor) {
  if (has_anchor) {
    printf(",\"anchor\":{\"paragraph\":%" PRId32 ",\"offset\":%" PRId32,
           anchor->paragraph, anchor->offset);

    if (anchor->has_origin_x)
      printf(",\"originX\":%.17g", anchor->origin_x);
    else
      printf(",\"originX\":null");

    printf("}");
  } else {
    printf(",\"anchor\":null");
  }
}

/* An anchor, in the indented text form shared by a stroke's and an image's. */
static void print_anchor_text(const rm_text_anchor* anchor) {
  printf("paragraph=%" PRId32 " offset=%" PRId32, anchor->paragraph,
         anchor->offset);

  if (anchor->has_origin_x)
    printf(" origin-x=%.17g", anchor->origin_x);
  else
    printf(" origin-x=-");
}

/* The callbacks one output form supplies to `walk_page`, called in the order
 * the page's fields are dumped. Each `*_begin` for a list gets the list's
 * length; each record gets its index in that list, which the text form prints
 * and the JSON form uses to place its commas. */
typedef struct dump_emitter {
  /* The page's name and its scalar fields, before any list. */
  void (*page_begin)(const rm_page* page, const char* name);
  /* The opening of the stroke list, with its length. */
  void (*strokes_begin)(size_t count);
  /* One stroke's own fields, before its points. */
  void (*stroke_begin)(size_t index, const rm_stroke* stroke);
  /* One point of the current stroke. */
  void (*point)(size_t index, const rm_stroke_point* point);
  /* The close of the current stroke, after its last point. */
  void (*stroke_end)(void);
  /* The close of the stroke list. */
  void (*strokes_end)(void);
  /* The opening of the highlight list, with its length. */
  void (*highlights_begin)(size_t count);
  /* One highlight's own fields, before its rectangles. */
  void (*highlight_begin)(size_t index, const rm_highlight* highlight);
  /* One rectangle of the current highlight. */
  void (*rect)(size_t index, const rm_rect* rectangle);
  /* The close of the current highlight, after its last rectangle. */
  void (*highlight_end)(void);
  /* The close of the highlight list. */
  void (*highlights_end)(void);
  /* The opening of the image list, with its length. */
  void (*images_begin)(size_t count);
  /* One image's own fields, before its four vertices. */
  void (*image_begin)(size_t index, const rm_page_image* image);
  /* One corner of the current image. */
  void (*vertex)(size_t index, const rm_image_vertex* vertex);
  /* The close of the current image, after its last vertex. */
  void (*image_end)(void);
  /* The close of the image list. */
  void (*images_end)(void);
  /* A page that carries no typed text, in place of the whole text section. */
  void (*no_text)(void);
  /* The text block's own fields and the opening of its paragraph list. */
  void (*text_begin)(const rm_text_block* text);
  /* One paragraph's own fields, before its face runs. */
  void (*paragraph_begin)(size_t index, const rm_paragraph* paragraph);
  /* One face run of the current paragraph. */
  void (*face)(size_t index, const rm_face_run* run);
  /* The close of the current paragraph, after its last face run. */
  void (*paragraph_end)(void);
  /* The close of the paragraph list and of the text block. */
  void (*text_end)(void);
  /* The close of the page, after its text or its `no_text`. */
  void (*page_end)(void);
} dump_emitter;

/* Walks every field of `page` once, in dump order, and hands each record to
 * `emit`. Both output forms go through here, so they cannot drift apart in
 * what they cover or in the order they cover it. */
static void walk_page(const dump_emitter* emit, const rm_page* page,
                      const char* name) {
  emit->page_begin(page, name);
  emit->strokes_begin(page->stroke_count);

  for (size_t i = 0; i < page->stroke_count; i += 1) {
    const rm_stroke* stroke = &page->strokes[i];
    emit->stroke_begin(i, stroke);

    for (size_t p = 0; p < stroke->point_count; p += 1)
      emit->point(p, &stroke->points[p]);

    emit->stroke_end();
  }

  emit->strokes_end();
  emit->highlights_begin(page->highlight_count);

  for (size_t i = 0; i < page->highlight_count; i += 1) {
    const rm_highlight* highlight = &page->highlights[i];
    emit->highlight_begin(i, highlight);

    for (size_t r = 0; r < highlight->rectangle_count; r += 1)
      emit->rect(r, &highlight->rectangles[r]);

    emit->highlight_end();
  }

  emit->highlights_end();
  emit->images_begin(page->image_count);

  for (size_t i = 0; i < page->image_count; i += 1) {
    const rm_page_image* image = &page->images[i];
    emit->image_begin(i, image);

    for (size_t v = 0; v < 4; v += 1) emit->vertex(v, &image->vertices[v]);

    emit->image_end();
  }

  emit->images_end();

  if (!page->has_text) {
    emit->no_text();
    emit->page_end();
    return;
  }

  emit->text_begin(&page->text);

  for (size_t i = 0; i < page->text.paragraph_count; i += 1) {
    const rm_paragraph* paragraph = &page->text.paragraphs[i];
    emit->paragraph_begin(i, paragraph);

    for (size_t f = 0; f < paragraph->face_count; f += 1)
      emit->face(f, &paragraph->faces[f]);

    emit->paragraph_end();
  }

  emit->text_end();
  emit->page_end();
}

/* The callback for a list or record close the text form does not mark: its
 * indentation alone shows where a record ends. */
static void text_nothing(void) {}

/* The text form's page line and scalar fields. */
static void text_page_begin(const rm_page* page, const char* name) {
  printf("page %s\n", name);
  printf("  skipped-blocks %zu\n", page->skipped_blocks);
  printf("  anchored-strokes %zu\n", page->anchored_strokes);

  if (page->has_paper_size) {
    printf("  paper-size %.17g %.17g\n", page->paper_size.width,
           page->paper_size.height);
  } else {
    printf("  paper-size -\n");
  }

  printf("  background-visible %d\n", page->background_visible ? 1 : 0);
  printf("  root-document-visible %d\n", page->root_document_visible ? 1 : 0);
}

/* The text form's stroke count line. */
static void text_strokes_begin(size_t count) {
  printf("  strokes %zu\n", count);
}

/* The text form's one line of a stroke's own fields. */
static void text_stroke_begin(size_t index, const rm_stroke* stroke) {
  printf("    stroke %zu tool=%s color=%d thickness=%.17g points=%zu", index,
         tool_name(stroke->tool), (int)stroke->color, stroke->thickness_scale,
         stroke->point_count);

  if (stroke->has_argb)
    printf(" argb=%08" PRIx32, stroke->argb);
  else
    printf(" argb=-");

  if (stroke->has_anchor) {
    printf(" anchor=");
    print_anchor_text(&stroke->anchor);
  } else {
    printf(" anchor=-");
  }

  if (stroke->has_source_id) {
    printf(" source=%u:%" PRIu64, (unsigned)stroke->source_id.author,
           stroke->source_id.counter);
  } else {
    printf(" source=-");
  }

  printf("\n");
}

/* The text form's line for one stroke point, at float precision. */
static void text_point(size_t index, const rm_stroke_point* point) {
  printf("      point %zu x=%.9g y=%.9g width=%.9g pressure=%.9g speed=%.9g\n",
         index, (double)point->x, (double)point->y, (double)point->width,
         (double)point->pressure, (double)point->speed);
}

/* The text form's highlight count line. */
static void text_highlights_begin(size_t count) {
  printf("  highlights %zu\n", count);
}

/* The text form's one line of a highlight's own fields, its text quoted. */
static void text_highlight_begin(size_t index, const rm_highlight* highlight) {
  printf("    highlight %zu color=%d rectangles=%zu", index,
         (int)highlight->color, highlight->rectangle_count);

  if (highlight->has_argb)
    printf(" argb=%08" PRIx32, highlight->argb);
  else
    printf(" argb=-");

  printf(" text=");

  if (highlight->has_text) {
    printf("\"");
    print_escaped(stdout, highlight->text);
    printf("\"");
  } else {
    printf("-");
  }

  printf("\n");
}

/* The text form's line for one highlight rectangle. */
static void text_rect(size_t index, const rm_rect* rectangle) {
  printf("      rect %zu x=%.17g y=%.17g width=%.17g height=%.17g\n", index,
         rectangle->x, rectangle->y, rectangle->width, rectangle->height);
}

/* The text form's image count line. */
static void text_images_begin(size_t count) { printf("  images %zu\n", count); }

/* The text form's one line of an image's own fields. */
static void text_image_begin(size_t index, const rm_page_image* image) {
  printf("    image %zu file=\"", index);
  print_escaped(stdout, image->file);
  printf("\" strokes-before=%zu", image->strokes_before);

  if (image->has_anchor) {
    printf(" anchor=");
    print_anchor_text(&image->anchor);
  } else {
    printf(" anchor=-");
  }

  printf("\n");
}

/* The text form's line for one image corner and its texture coordinates. */
static void text_vertex(size_t index, const rm_image_vertex* vertex) {
  printf("      vertex %zu x=%.17g y=%.17g u=%.17g v=%.17g\n", index, vertex->x,
         vertex->y, vertex->u, vertex->v);
}

/* The text form's marker for a page without typed text. */
static void text_no_text(void) { printf("  text -\n"); }

/* The text form's text-block line and paragraph count line. */
static void text_text_begin(const rm_text_block* text) {
  printf("  text origin-x=%.17g origin-y=%.17g", text->origin_x,
         text->origin_y);

  if (text->has_column_width)
    printf(" column-width=%.17g\n", text->column_width);
  else
    printf(" column-width=-\n");

  printf("    paragraphs %zu\n", text->paragraph_count);
}

/* The text form's one line of a paragraph: its text quoted, its format as
 * raw/second/third with `-` for an absent part, and its face-run count. */
static void text_paragraph_begin(size_t index, const rm_paragraph* paragraph) {
  printf("      paragraph %zu \"", index);
  print_escaped(stdout, paragraph->text);
  printf("\" format=");

  if (paragraph->has_format) {
    printf("%u/", (unsigned)paragraph->format.raw);

    if (paragraph->format.has_second)
      printf("%u/", (unsigned)paragraph->format.second);
    else
      printf("-/");

    if (paragraph->format.has_third)
      printf("%" PRIu32, paragraph->format.third);
    else
      printf("-");
  } else {
    printf("-");
  }

  printf(" faces=%zu\n", paragraph->face_count);
}

/* The text form's line for one face run, its range half-open. */
static void text_face(size_t index, const rm_face_run* run) {
  printf("        face %zu range=%" PRId32 "..<%" PRId32 " bold=%d italic=%d\n",
         index, run->start, run->end, run->bold ? 1 : 0, run->italic ? 1 : 0);
}

/* The indented, human-readable text form. */
static const dump_emitter TEXT_EMITTER = {
    .page_begin = text_page_begin,
    .strokes_begin = text_strokes_begin,
    .stroke_begin = text_stroke_begin,
    .point = text_point,
    .stroke_end = text_nothing,
    .strokes_end = text_nothing,
    .highlights_begin = text_highlights_begin,
    .highlight_begin = text_highlight_begin,
    .rect = text_rect,
    .highlight_end = text_nothing,
    .highlights_end = text_nothing,
    .images_begin = text_images_begin,
    .image_begin = text_image_begin,
    .vertex = text_vertex,
    .image_end = text_nothing,
    .images_end = text_nothing,
    .no_text = text_no_text,
    .text_begin = text_text_begin,
    .paragraph_begin = text_paragraph_begin,
    .face = text_face,
    .paragraph_end = text_nothing,
    .text_end = text_nothing,
    .page_end = text_nothing,
};

/* The separator the JSON form writes before the record at `index`: none
 * before the first, a comma before every other. */
static const char* json_comma(size_t index) { return index == 0 ? "" : ","; }

/* The JSON form's close of a record whose last member is an array. */
static void json_close_record(void) { printf("]}"); }

/* The JSON form's close of a top-level list. */
static void json_close_list(void) { printf("]"); }

/* The JSON form's opening brace, name and scalar members. */
static void json_page_begin(const rm_page* page, const char* name) {
  printf("{\"name\":\"");
  print_escaped(stdout, (rm_str){.bytes = name, .length = strlen(name)});
  printf("\",\"skippedBlocks\":%zu,\"anchoredStrokes\":%zu",
         page->skipped_blocks, page->anchored_strokes);

  if (page->has_paper_size) {
    printf(",\"paperSize\":{\"width\":%.17g,\"height\":%.17g}",
           page->paper_size.width, page->paper_size.height);
  } else {
    printf(",\"paperSize\":null");
  }

  printf(",\"backgroundVisible\":%s,\"rootDocumentVisible\":%s",
         page->background_visible ? "true" : "false",
         page->root_document_visible ? "true" : "false");
}

/* The JSON form's opening of the stroke array; its length is implicit. */
static void json_strokes_begin(size_t count) {
  (void)count;
  printf(",\"strokes\":[");
}

/* The JSON form's members of one stroke, up to the opening of its points. */
static void json_stroke_begin(size_t index, const rm_stroke* stroke) {
  printf("%s{\"tool\":\"%s\",\"color\":%d,\"thickness\":%.17g",
         json_comma(index), tool_name(stroke->tool), (int)stroke->color,
         stroke->thickness_scale);

  if (stroke->has_argb)
    printf(",\"argb\":%" PRIu32, stroke->argb);
  else
    printf(",\"argb\":null");

  print_anchor_json(stroke->has_anchor, &stroke->anchor);

  if (stroke->has_source_id) {
    printf(",\"sourceId\":\"%u:%" PRIu64 "\"",
           (unsigned)stroke->source_id.author, stroke->source_id.counter);
  } else {
    printf(",\"sourceId\":null");
  }

  printf(",\"points\":[");
}

/* The JSON form's object for one stroke point, at float precision. */
static void json_point(size_t index, const rm_stroke_point* point) {
  printf(
      "%s{\"x\":%.9g,\"y\":%.9g,\"width\":%.9g,\"pressure\":%.9g,\"speed\":"
      "%.9g}",
      json_comma(index), (double)point->x, (double)point->y,
      (double)point->width, (double)point->pressure, (double)point->speed);
}

/* The JSON form's opening of the highlight array. */
static void json_highlights_begin(size_t count) {
  (void)count;
  printf(",\"highlights\":[");
}

/* The JSON form's members of one highlight, up to the opening of its
 * rectangles. */
static void json_highlight_begin(size_t index, const rm_highlight* highlight) {
  printf("%s{\"color\":%d", json_comma(index), (int)highlight->color);

  if (highlight->has_argb)
    printf(",\"argb\":%" PRIu32, highlight->argb);
  else
    printf(",\"argb\":null");

  printf(",\"text\":");

  if (highlight->has_text) {
    printf("\"");
    print_escaped(stdout, highlight->text);
    printf("\"");
  } else {
    printf("null");
  }

  printf(",\"rectangles\":[");
}

/* The JSON form's object for one highlight rectangle. */
static void json_rect(size_t index, const rm_rect* rectangle) {
  printf("%s{\"x\":%.17g,\"y\":%.17g,\"width\":%.17g,\"height\":%.17g}",
         json_comma(index), rectangle->x, rectangle->y, rectangle->width,
         rectangle->height);
}

/* The JSON form's opening of the image array. */
static void json_images_begin(size_t count) {
  (void)count;
  printf(",\"images\":[");
}

/* The JSON form's members of one image, up to the opening of its vertices. */
static void json_image_begin(size_t index, const rm_page_image* image) {
  printf("%s{\"file\":\"", json_comma(index));
  print_escaped(stdout, image->file);
  printf("\",\"strokesBefore\":%zu", image->strokes_before);
  print_anchor_json(image->has_anchor, &image->anchor);
  printf(",\"vertices\":[");
}

/* The JSON form's object for one image corner. */
static void json_vertex(size_t index, const rm_image_vertex* vertex) {
  printf("%s{\"x\":%.17g,\"y\":%.17g,\"u\":%.17g,\"v\":%.17g}",
         json_comma(index), vertex->x, vertex->y, vertex->u, vertex->v);
}

/* The JSON form's null text member, for a page without typed text. */
static void json_no_text(void) { printf(",\"text\":null"); }

/* The JSON form's text object members, up to the opening of its paragraphs. */
static void json_text_begin(const rm_text_block* text) {
  printf(",\"text\":{\"originX\":%.17g,\"originY\":%.17g", text->origin_x,
         text->origin_y);

  if (text->has_column_width)
    printf(",\"columnWidth\":%.17g", text->column_width);
  else
    printf(",\"columnWidth\":null");

  printf(",\"paragraphs\":[");
}

/* The JSON form's members of one paragraph, up to the opening of its face
 * runs; an absent format part is null. */
static void json_paragraph_begin(size_t index, const rm_paragraph* paragraph) {
  printf("%s{\"text\":\"", json_comma(index));
  print_escaped(stdout, paragraph->text);
  printf("\",\"format\":");

  if (paragraph->has_format) {
    printf("{\"raw\":%u,", (unsigned)paragraph->format.raw);

    if (paragraph->format.has_second)
      printf("\"second\":%u,", (unsigned)paragraph->format.second);
    else
      printf("\"second\":null,");

    if (paragraph->format.has_third)
      printf("\"third\":%" PRIu32 "}", paragraph->format.third);
    else
      printf("\"third\":null}");
  } else {
    printf("null");
  }

  printf(",\"faces\":[");
}

/* The JSON form's object for one face run. */
static void json_face(size_t index, const rm_face_run* run) {
  printf("%s{\"start\":%" PRId32 ",\"end\":%" PRId32
         ",\"bold\":%s,\"italic\":%s}",
         json_comma(index), run->start, run->end, run->bold ? "true" : "false",
         run->italic ? "true" : "false");
}

/* The JSON form's close of the paragraph array and of the text object. */
static void json_text_end(void) { printf("]}"); }

/* The JSON form's closing brace and the newline that ends the page's line. */
static void json_page_end(void) { printf("}\n"); }

/* The one-line-per-page JSON form, with the same fields as the text form. */
static const dump_emitter JSON_EMITTER = {
    .page_begin = json_page_begin,
    .strokes_begin = json_strokes_begin,
    .stroke_begin = json_stroke_begin,
    .point = json_point,
    .stroke_end = json_close_record,
    .strokes_end = json_close_list,
    .highlights_begin = json_highlights_begin,
    .highlight_begin = json_highlight_begin,
    .rect = json_rect,
    .highlight_end = json_close_record,
    .highlights_end = json_close_list,
    .images_begin = json_images_begin,
    .image_begin = json_image_begin,
    .vertex = json_vertex,
    .image_end = json_close_record,
    .images_end = json_close_list,
    .no_text = json_no_text,
    .text_begin = json_text_begin,
    .paragraph_begin = json_paragraph_begin,
    .face = json_face,
    .paragraph_end = json_close_record,
    .text_end = json_text_end,
    .page_end = json_page_end,
};

/* The whole of `path`, malloc'd; null on any failure to open, size or read
 * it in full. */
static unsigned char* read_file(const char* path, size_t* out_size) {
  FILE* file = fopen(path, "rb");

  if (file == nullptr) return nullptr;

  if (fseek(file, 0, SEEK_END) != 0) {
    fclose(file);
    return nullptr;
  }

  long size = ftell(file);

  if (size < 0 || (uintmax_t)size >= (uintmax_t)SIZE_MAX) {
    fclose(file);
    return nullptr;
  }

  rewind(file);
  unsigned char* bytes = malloc((size_t)size + 1u);

  if (bytes == nullptr) {
    fclose(file);
    return nullptr;
  }

  size_t read = fread(bytes, 1, (size_t)size, file);
  fclose(file);

  if (read != (size_t)size) {
    free(bytes);
    return nullptr;
  }

  *out_size = read;
  return bytes;
}

/* Both separators: the tool builds on Windows, where a path is spelled with
 * backslashes and the name would otherwise come out as the whole path. */
static const char* basename_of(const char* path) {
  const char* name = path;

  for (const char* at = path; *at != '\0'; at += 1) {
    if (*at == '/' || *at == '\\') name = at + 1;
  }

  return name;
}

/* Read each `.rm` file named on the command line, parse it, and print it as
 * JSON or as the indented text form, per `--json`. */
int main(int argc, char** argv) {
  bool json = false;
  bool quiet = false;
  int first = 1;

  for (; first < argc; first += 1) {
    if (strcmp(argv[first], "--json") == 0)
      json = true;
    else if (strcmp(argv[first], "--quiet") == 0)
      quiet = true;
    else if (strcmp(argv[first], "--help") == 0 ||
             strcmp(argv[first], "-h") == 0) {
      usage(stdout);
      return 0;
    } else if (argv[first][0] == '-' && argv[first][1] != '\0') {
      fprintf(stderr, "rmdump: unknown option %s\n", argv[first]);
      usage(stderr);
      return 2;
    } else {
      break;
    }
  }

  if (first >= argc) {
    usage(stderr);
    return 2;
  }

  if (!quiet) rm_log_install(sink, nullptr);

  int failures = 0;

  for (int i = first; i < argc; i += 1) {
    size_t size = 0;
    unsigned char* bytes = read_file(argv[i], &size);

    if (bytes == nullptr) {
      fprintf(stderr, "rmdump: cannot read %s\n", argv[i]);
      failures += 1;
      continue;
    }

    rm_page* page = nullptr;
    rm_error error;
    rm_status status = rm_parse_page(bytes, size, &page, &error);
    free(bytes);

    if (status != RM_OK) {
      fprintf(stderr, "rmdump: %s: %s", argv[i], rm_status_string(status));

      if (status == RM_ERR_UNSUPPORTED_VERSION)
        fprintf(stderr, " (version %d)", error.version);
      else if (error.message[0] != '\0')
        fprintf(stderr, " (%s)", error.message);

      fprintf(stderr, "\n");
      failures += 1;
      continue;
    }

    walk_page(json ? &JSON_EMITTER : &TEXT_EMITTER, page, basename_of(argv[i]));

    rm_page_free(page);
  }

  if (fflush(stdout) != 0 || ferror(stdout)) {
    fprintf(stderr, "rmdump: stdout write failed\n");
    return 1;
  }

  return failures == 0 ? 0 : 1;
}
