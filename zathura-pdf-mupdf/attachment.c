#include "plugin.h"
#include "utils.h"
#include <mupdf/pdf.h>

girara_list_t* pdf_document_attachments_get(zathura_document_t* document, void* data, zathura_error_t* error) {
  if (document == NULL || data == NULL) {
    if (error != NULL) {
      *error = ZATHURA_ERROR_INVALID_ARGUMENTS;
    }
    goto error_ret;
  }

  mupdf_document_t* mupdf_document = data;

  /* Setup attachment list */
  girara_list_t* list = girara_list_new_with_free((girara_free_function_t)g_free);
  if (list == NULL) {
    if (error != NULL) {
      *error = ZATHURA_ERROR_OUT_OF_MEMORY;
    }
    return NULL;
  }

  /* Extract attachments */
  g_mutex_lock(&mupdf_document->mutex);
  fz_try(mupdf_document->ctx) {
    pdf_document* pdf_doc = pdf_specifics(mupdf_document->ctx, mupdf_document->document);
    /* only PDF files have attachments */
    if (pdf_doc == NULL) {
      break;
    }
    pdf_filespec_params fs_params;
    int n_objects = pdf_xref_len(mupdf_document->ctx, pdf_doc);

    for (int i = 1; i < n_objects; ++i) {
      pdf_obj* obj = pdf_load_object(mupdf_document->ctx, pdf_doc, i);
      if (pdf_is_embedded_file(mupdf_document->ctx, obj)) {
        pdf_get_filespec_params(mupdf_document->ctx, obj, &fs_params);
        girara_list_append(list, g_strdup(fs_params.filename));
      }
      pdf_drop_obj(mupdf_document->ctx, obj);
    }
  }
  fz_catch(mupdf_document->ctx) {
    if (error != NULL) {
      *error = ZATHURA_ERROR_UNKNOWN;
    }
    g_mutex_unlock(&mupdf_document->mutex);
    goto error_free;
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

zathura_error_t pdf_document_attachment_save(zathura_document_t* document, void* data, const char* name,
                                             const char* file) {
  if (document == NULL || data == NULL) {
    return ZATHURA_ERROR_INVALID_ARGUMENTS;
  }
  mupdf_document_t* mupdf_document = data;

  g_mutex_lock(&mupdf_document->mutex);
  fz_try(mupdf_document->ctx) {
    pdf_document* pdf_doc = pdf_specifics(mupdf_document->ctx, mupdf_document->document);
    if (pdf_doc == NULL) {
      fz_throw(mupdf_document->ctx, FZ_ERROR_UNSUPPORTED, "only PDF files have attachments");
    }
    pdf_filespec_params fs_params;
    int n_objects = pdf_xref_len(mupdf_document->ctx, pdf_doc);

    for (int i = 1; i < n_objects; ++i) {
      pdf_obj* obj = pdf_load_object(mupdf_document->ctx, pdf_doc, i);
      if (pdf_is_embedded_file(mupdf_document->ctx, obj)) {
        pdf_get_filespec_params(mupdf_document->ctx, obj, &fs_params);
        if (strcmp(fs_params.filename, name) == 0) {
          fz_buffer* buf = pdf_load_embedded_file_contents(mupdf_document->ctx, obj);
          fz_save_buffer(mupdf_document->ctx, buf, file);
          fz_drop_buffer(mupdf_document->ctx, buf);
          pdf_drop_obj(mupdf_document->ctx, obj);
          break;
        }
      }
      pdf_drop_obj(mupdf_document->ctx, obj);
    }
  }
  fz_catch(mupdf_document->ctx) {
    fz_report_error(mupdf_document->ctx);
    g_mutex_unlock(&mupdf_document->mutex);
    return ZATHURA_ERROR_UNKNOWN;
  }
  g_mutex_unlock(&mupdf_document->mutex);

  return ZATHURA_ERROR_OK;
}
