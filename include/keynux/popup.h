/* XDG 弹层：把 xdg_popup 挂入对应父窗口的场景树并参与约束。 */
#pragma once

struct kx_server;

void kx_popup_init(struct kx_server *server);
