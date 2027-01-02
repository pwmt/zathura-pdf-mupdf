/* SPDX-License-Identifier: Zlib */

#include <math.h>
#include <string.h>

#include "utils.h"

void mupdf_page_extract_text(mupdf_document_t* mupdf_document, mupdf_page_t* mupdf_page) {
  if (mupdf_document == NULL || mupdf_document->ctx == NULL || mupdf_page == NULL || mupdf_page->text == NULL) {
    return;
  }

  fz_device* volatile text_device = NULL;

  fz_try(mupdf_page->ctx) {
    fz_stext_options stext_options;
    stext_options.flags = FZ_STEXT_PRESERVE_IMAGES;
    text_device         = fz_new_stext_device(mupdf_page->ctx, mupdf_page->text, &stext_options);

    fz_run_page(mupdf_page->ctx, mupdf_page->page, text_device, fz_identity, NULL);
  }
  fz_always(mupdf_document->ctx) {
    fz_close_device(mupdf_page->ctx, text_device);
    fz_drop_device(mupdf_page->ctx, text_device);
  }
  fz_catch(mupdf_document->ctx) {}

  mupdf_page->extracted_text = true;
}

zathura_link_type_t mupdf_link_get_target(mupdf_document_t* mupdf_document, const char* uri,
                                          zathura_link_target_t* target) {
  fz_context* ctx = mupdf_document->ctx;

  if (fz_is_external_link(ctx, uri) == 1) {
    target->value = (char*)uri;
    return strstr(uri, "file://") == uri ? ZATHURA_LINK_GOTO_REMOTE : ZATHURA_LINK_URI;
  }

  static const zathura_link_destination_type_t destination_types[] = {
      [FZ_LINK_DEST_FIT] = ZATHURA_LINK_DESTINATION_FIT,    [FZ_LINK_DEST_FIT_B] = ZATHURA_LINK_DESTINATION_FITB,
      [FZ_LINK_DEST_FIT_H] = ZATHURA_LINK_DESTINATION_FITH, [FZ_LINK_DEST_FIT_BH] = ZATHURA_LINK_DESTINATION_FITBH,
      [FZ_LINK_DEST_FIT_V] = ZATHURA_LINK_DESTINATION_FITV, [FZ_LINK_DEST_FIT_BV] = ZATHURA_LINK_DESTINATION_FITBV,
      [FZ_LINK_DEST_FIT_R] = ZATHURA_LINK_DESTINATION_FITR, [FZ_LINK_DEST_XYZ] = ZATHURA_LINK_DESTINATION_XYZ,
  };

  fz_link_dest dest;
  int page_number = -1;
  fz_var(page_number);
  fz_try(ctx) {
    dest        = fz_resolve_link_dest(ctx, mupdf_document->document, uri);
    page_number = fz_page_number_from_location(ctx, mupdf_document->document, dest.loc);
  }
  fz_catch(ctx) {
    fz_report_error(ctx);
    return ZATHURA_LINK_INVALID;
  }
  if (page_number < 0) {
    return ZATHURA_LINK_INVALID;
  }

  target->destination_type = destination_types[dest.type];
  target->page_number      = page_number;
  if (!isnan(dest.x)) {
    target->left = dest.x;
  }
  if (!isnan(dest.y)) {
    target->top = dest.y;
  }
  if (dest.type == FZ_LINK_DEST_FIT_R) {
    target->right  = dest.x + dest.w;
    target->bottom = dest.y + dest.h;
  }
#if FZ_VERSION_MAJOR > 1 || FZ_VERSION_MINOR >= 28
  /* older versions of mupdf report 100% for links that keep the zoom */
  if (dest.type == FZ_LINK_DEST_XYZ && dest.zoom > 0) {
    target->zoom = dest.zoom / 100;
  }
#endif
  return ZATHURA_LINK_GOTO_DEST;
}
