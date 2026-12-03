/* 窗口角色判定：把输入法自身窗口与普通应用窗口分开。 */
#pragma once

#include <stdbool.h>

/* app_id/class 与标题任一命中输入法标识时返回 true。
 * 输入法窗口不得进入平铺布局，也不得占用键盘焦点。 */
bool kx_role_is_input_method(const char *app_id, const char *title);
