#pragma once
#include <BEMod.h>

struct _设置窗口 : 窗口
{
	SciterDom dom;

	void 绑定JS桥接();

	void 事件_创建完毕();

#pragma region 组件成员
	struct _st : SciterUI {

	} st;
#pragma endregion
	void 载入(窗口* 父窗 = 0, bool 模态 = 0);
	void 完毕(bool 模态 = 0);
}; extern _设置窗口 设置窗口;
