/* SPDX-License-Identifier: Zlib */

#include <glib.h>

#include "plugin.h"

/* reading the page needs the document, drawing the list does not */
static fz_display_list* record_page(mupdf_page_t* mupdf_page, fz_rect area, fz_matrix scale) {
  fz_context* ctx               = mupdf_page->ctx;
  fz_display_list* display_list = NULL;
  fz_device* device             = NULL;

  fz_var(display_list);
  fz_var(device);
  fz_try(ctx) {
    display_list = fz_new_display_list(ctx, area);
    device       = fz_new_list_device(ctx, display_list);
    fz_run_page(ctx, mupdf_page->page, device, scale, NULL);
    fz_close_device(ctx, device);
  }
  fz_always(ctx) {
    fz_drop_device(ctx, device);
  }
  fz_catch(ctx) {
    fz_report_error(ctx);
    fz_drop_display_list(ctx, display_list);
    return NULL;
  }
  return display_list;
}

static bool draw_list(fz_context* ctx, fz_display_list* display_list, unsigned char* image, fz_rect area) {
  fz_pixmap* pixmap = NULL;
  fz_device* device = NULL;
  bool drawn        = true;

  fz_var(pixmap);
  fz_var(device);
  fz_var(drawn);
  fz_try(ctx) {
    pixmap = fz_new_pixmap_with_bbox_and_data(ctx, fz_device_bgr(ctx), fz_irect_from_rect(area), NULL, 1, image);
    fz_clear_pixmap_with_value(ctx, pixmap, 0xFF);
    device = fz_new_draw_device(ctx, fz_identity, pixmap);
    fz_run_display_list(ctx, display_list, device, fz_identity, area, NULL);
    fz_close_device(ctx, device);
  }
  fz_always(ctx) {
    fz_drop_device(ctx, device);
    fz_drop_pixmap(ctx, pixmap);
  }
  fz_catch(ctx) {
    fz_report_error(ctx);
    drawn = false;
  }
  return drawn;
}

zathura_error_t pdf_page_render_cairo(zathura_page_t* page, void* data, cairo_t* cairo, bool GIRARA_UNUSED(printing)) {
  mupdf_page_t* mupdf_page = data;

  if (page == NULL || mupdf_page == NULL) {
    return ZATHURA_ERROR_INVALID_ARGUMENTS;
  }

  cairo_surface_t* surface = cairo_get_target(cairo);
  if (surface == NULL || cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS ||
      cairo_surface_get_type(surface) != CAIRO_SURFACE_TYPE_IMAGE) {
    return ZATHURA_ERROR_UNKNOWN;
  }

  zathura_document_t* document = zathura_page_get_document(page);
  if (document == NULL) {
    return ZATHURA_ERROR_UNKNOWN;
  }

  unsigned int page_width  = cairo_image_surface_get_width(surface);
  unsigned int page_height = cairo_image_surface_get_height(surface);

  const fz_matrix scale =
      fz_scale(page_width / zathura_page_get_width(page), page_height / zathura_page_get_height(page));
  const fz_rect area               = {.x1 = page_width, .y1 = page_height};
  mupdf_document_t* mupdf_document = zathura_document_get_data(document);

  /* a context of its own allows other functions to use the document while the page is drawn */
  g_mutex_lock(&mupdf_document->mutex);
  fz_display_list* display_list = record_page(mupdf_page, area, scale);
  fz_context* ctx               = display_list != NULL ? fz_clone_context(mupdf_document->ctx) : NULL;
  if (ctx == NULL) {
    fz_drop_display_list(mupdf_document->ctx, display_list);
    g_mutex_unlock(&mupdf_document->mutex);
    return ZATHURA_ERROR_UNKNOWN;
  }
  g_mutex_unlock(&mupdf_document->mutex);

  const bool drawn = draw_list(ctx, display_list, cairo_image_surface_get_data(surface), area);
  fz_drop_display_list(ctx, display_list);
  fz_drop_context(ctx);

  return drawn == true ? ZATHURA_ERROR_OK : ZATHURA_ERROR_UNKNOWN;
}
