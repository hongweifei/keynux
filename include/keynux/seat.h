/* Wayland seat 装配：指针、键盘、输入设备与选区。 */
#pragma once

struct kx_server;

void kx_seat_init(struct kx_server *server);
void kx_seat_update_capabilities(struct kx_server *server);
