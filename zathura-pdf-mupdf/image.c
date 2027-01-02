/* SPDX-License-Identifier: Zlib */

#include <glib.h>
#include <girara/datastructures.h>
#include <mupdf/pdf.h>

#include "plugin.h"
#include "utils.h"

static void pdf_zathura_image_free(void* image) {
  g_free(image);
}

girara_list_t* pdf_page_images_get(zathura_page_t* page, void* data, zathura_error_t* error) {
  mupdf_page_t* mupdf_page = data;

  if (page == NULL) {
    if (error != NULL) {
      *error = ZATHURA_ERROR_INVALID_ARGUMENTS;
    }
    goto error_ret;
  }

  girara_list_t* list          = NULL;
  zathura_document_t* document = zathura_page_get_document(page);
  if (document == NULL) {
    goto error_ret;
  }

  mupdf_document_t* mupdf_document = zathura_document_get_data(document);

  /* Setup image list */
  list = girara_list_new_with_free(pdf_zathura_image_free);
  if (list == NULL) {
    if (error != NULL) {
      *error = ZATHURA_ERROR_OUT_OF_MEMORY;
    }
    goto error_free;
  }

  /* Extract images */
  g_mutex_lock(&mupdf_document->mutex);
  if (!mupdf_page->extracted_text) {
    mupdf_page_extract_text(mupdf_document, mupdf_page);
  }

  for (fz_stext_block* block = mupdf_page->text->first_block; block; block = block->next) {
    if (block->type == FZ_STEXT_BLOCK_IMAGE) {
      zathura_image_t* zathura_image = g_malloc(sizeof(zathura_image_t));

      zathura_image->position.x1 = block->bbox.x0;
      zathura_image->position.y1 = block->bbox.y0;
      zathura_image->position.x2 = block->bbox.x1;
      zathura_image->position.y2 = block->bbox.y1;
      zathura_image->data        = block->u.i.image;

      girara_list_append(list, zathura_image);
    }
  }
  g_mutex_unlock(&mupdf_document->mutex);

  return list;

error_free:

  if (error != NULL && *error == ZATHURA_ERROR_OK) {
    *error = ZATHURA_ERROR_UNKNOWN;
  }

  if (list != NULL) {
    girara_list_free(list);
  }

error_ret:

  return NULL;
}

cairo_surface_t* pdf_page_image_get_cairo(zathura_page_t* page, void* data, zathura_image_t* image,
                                          zathura_error_t* error) {
  mupdf_page_t* mupdf_page = data;

  if (page == NULL || mupdf_page == NULL || image == NULL || image->data == NULL) {
    if (error != NULL) {
      *error = ZATHURA_ERROR_INVALID_ARGUMENTS;
    }
    goto error_ret;
  }

  zathura_document_t* document = zathura_page_get_document(page);
  if (document == NULL) {
    if (error != NULL) {
      *error = ZATHURA_ERROR_INVALID_ARGUMENTS;
    }
  }
  mupdf_document_t* mupdf_document = zathura_document_get_data(document);

  fz_context* ctx          = mupdf_page->ctx;
  fz_pixmap* pixmap        = NULL;
  cairo_surface_t* surface = NULL;

  g_mutex_lock(&mupdf_document->mutex);
  fz_var(pixmap);
  fz_var(surface);
  fz_try(ctx) {
    pixmap = fz_get_pixmap_from_image(ctx, image->data, NULL, NULL, 0, 0);

    /* masks have no colorspace and one component */
    if (fz_pixmap_colorspace(ctx, pixmap) != NULL) {
      fz_pixmap* rgb = fz_convert_pixmap(ctx, pixmap, fz_device_rgb(ctx), NULL, NULL, fz_default_color_params, 1);
      fz_drop_pixmap(ctx, pixmap);
      pixmap = rgb;
    }

    const int width  = fz_pixmap_width(ctx, pixmap);
    const int height = fz_pixmap_height(ctx, pixmap);
    const int n      = fz_pixmap_components(ctx, pixmap);

    /* only images with transparency have four components */
    surface = cairo_image_surface_create(n == 4 ? CAIRO_FORMAT_ARGB32 : CAIRO_FORMAT_RGB24, width, height);
    if (cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) {
      fz_throw(ctx, FZ_ERROR_LIMIT, "image is too large");
    }

    unsigned char* surface_data  = cairo_image_surface_get_data(surface);
    const int rowstride          = cairo_image_surface_get_stride(surface);
    const int stride             = fz_pixmap_stride(ctx, pixmap);
    const unsigned char* samples = fz_pixmap_samples(ctx, pixmap);

    for (int y = 0; y < height; y++) {
      const unsigned char* s = samples + (size_t)y * stride;
      unsigned char* p       = surface_data + (size_t)y * rowstride;
      for (int x = 0; x < width; x++, s += n, p += 4) {
        p[0] = n >= 3 ? s[2] : s[0];
        p[1] = n >= 3 ? s[1] : s[0];
        p[2] = s[0];
        p[3] = n == 4 ? s[3] : 255;
      }
    }
    cairo_surface_mark_dirty(surface);
  }
  fz_always(ctx) {
    fz_drop_pixmap(ctx, pixmap);
  }
  fz_catch(ctx) {
    fz_report_error(ctx);
    g_clear_pointer(&surface, cairo_surface_destroy);
    if (error != NULL) {
      *error = ZATHURA_ERROR_UNKNOWN;
    }
  }
  g_mutex_unlock(&mupdf_document->mutex);

  return surface;

error_ret:

  return NULL;
}
