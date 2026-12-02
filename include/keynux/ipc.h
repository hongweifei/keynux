/* 会话控制接口：Unix 域套接字上的行式 JSON 请求 */
#pragma once

struct kx_server;
struct kx_ipc;

struct kx_ipc *kx_ipc_create(struct kx_server *server);
void kx_ipc_destroy(struct kx_ipc *ipc);

/* 处理一条请求，返回调用方负责释放的响应字符串 */
char *kx_ipc_dispatch(struct kx_server *server, const char *request);
