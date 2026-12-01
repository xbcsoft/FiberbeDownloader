#include "../设置窗口.h"

void _设置窗口::载入(窗口* 父窗, bool 模态)
{
	if (窗口句柄) return;

	窗口::参数 cs{ 0, 0, 390, 375 };
	cs.标题 = L"设置中心";
	cs.位置 = 窗口位置::居中;
	cs.边框 = 窗口边框::普通固定边框;
	cs.在任务栏显示 = false;
	窗口::创建(cs, 父窗, 模态);

	this->完毕(模态);
}

void _设置窗口::完毕(bool 模态)
{
	SciterUI::引擎参数 cs;
#ifdef _DEBUG
	cs.文件_html = "settings.html";
#else
	SciterZip z;
	if (z.打开(R::htmZip)) {
		Bytes b = z.读取成员("settings.html");
		if (b) {
			cs.内存_zip = R::htmZip;
			cs.内存_html = StrU8((const char*)b.buf, b.size);
			cs.内存_url = "file:///settings.html";
		}
	}
#endif

	st.绑定(cs, this);
	dom = st.取文档模型();
	窗口::完毕(模态);
}
