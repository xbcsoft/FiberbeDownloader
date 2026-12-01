#pragma once
#include <BEMod.h>

struct _托盘菜单 : 窗口
{
	SciterDom dom;

	void 事件_创建本体();

	LRESULT 挂接消息(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) override;

	virtual void 弹出(可空<int> screenX = 空, 可空<int> screenY = 空);

#pragma region 组件成员
	SciterUI st;
#pragma endregion
	void 载入(窗口* 父窗 = 0, bool 模态 = 0);
	void 完毕(bool 模态 = 0);
}; extern _托盘菜单 托盘菜单;
