/* Stage 布局：标签、平铺、焦点顺序与工作区高度。 */
#pragma once

#include "keynux/core.h"

struct kx_server;
struct kx_output;
struct kx_view;

void kx_layout_init(struct kx_server *server);
void kx_layout_add_view(struct kx_server *server, struct kx_view *view);
void kx_layout_remove_view(struct kx_server *server, struct kx_view *view);
void kx_layout_focus_next(struct kx_server *server, int direction);
void kx_layout_focus_index(struct kx_server *server, int index);
void kx_layout_close_active(struct kx_server *server);
void kx_layout_set_mode(struct kx_server *server, enum kx_layout_mode mode);
void kx_layout_relayout(struct kx_server *server);
int kx_layout_bar_height(struct kx_server *server);
int kx_layout_bar_height_for(struct kx_output *output);
int kx_layout_tab_index(struct kx_server *server, struct kx_view *view);
