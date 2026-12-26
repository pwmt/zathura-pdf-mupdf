/* SPDX-License-Identifier: Zlib */

#include <girara/datastructures.h>

#include "plugin.h"
#include "utils.h"

static void build_index(mupdf_document_t* mupdf_document, fz_outline* outline, girara_tree_node_t* root);

girara_tree_node_t* pdf_document_index_generate(zathura_document_t* document, void* data, zathura_error_t* error) {
  if (document == NULL || data == NULL) {
    if (error != NULL) {
      *error = ZATHURA_ERROR_INVALID_ARGUMENTS;
    }
    return NULL;
  }

  mupdf_document_t* mupdf_document = data;
  g_mutex_lock(&mupdf_document->mutex);

  /* get outline */
  fz_outline* outline = NULL;
  fz_var(outline);
  fz_try(mupdf_document->ctx) {
    outline = fz_load_outline(mupdf_document->ctx, mupdf_document->document);
  }
  fz_catch(mupdf_document->ctx) {
    fz_report_error(mupdf_document->ctx);
  }
  if (outline == NULL) {
    g_mutex_unlock(&mupdf_document->mutex);
    if (error != NULL) {
      *error = ZATHURA_ERROR_UNKNOWN;
    }
    return NULL;
  }

  /* generate index */
  girara_tree_node_t* root = girara_node_new(zathura_index_element_new("ROOT"));
  build_index(mupdf_document, outline, root);

  /* free outline */
  fz_drop_outline(mupdf_document->ctx, outline);

  g_mutex_unlock(&mupdf_document->mutex);
  return root;
}

static void build_index(mupdf_document_t* mupdf_document, fz_outline* outline, girara_tree_node_t* root) {
  if (outline == NULL || root == NULL) {
    return;
  }

  while (outline != NULL) {
    zathura_index_element_t* index_element = zathura_index_element_new(outline->title != NULL ? outline->title : "");
    zathura_link_target_t target           = {ZATHURA_LINK_DESTINATION_UNKNOWN, NULL, 0, -1, -1, -1, -1, 0};
    zathura_link_type_t type               = ZATHURA_LINK_INVALID;
    zathura_rectangle_t rect               = {.x1 = 0, .y1 = 0, .x2 = 0, .y2 = 0};

    if (outline->uri != NULL) {
      type = mupdf_link_get_target(mupdf_document, outline->uri, &target);
    }
    /* keep entries without a valid target because they can have children */
    if (type == ZATHURA_LINK_INVALID) {
      type = ZATHURA_LINK_NONE;
    }

    index_element->link = zathura_link_new(type, rect, target);
    if (index_element->link == NULL) {
      outline = outline->next;
      continue;
    }

    girara_tree_node_t* node = girara_node_append_data(root, index_element);

    if (outline->down != NULL) {
      build_index(mupdf_document, outline->down, node);
    }

    outline = outline->next;
  }
}
