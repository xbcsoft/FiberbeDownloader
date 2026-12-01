#include "../_启动窗口.h"

void __启动窗口::载入(窗口* 父窗, bool 模态)
{
	if (窗口句柄)return;

	窗口::参数 cs{ 0, 0, 420, 600 };
	cs.标题 = L"多协程下载器";
	cs.位置 = 窗口位置::居中;
	cs.最大化按钮 = true;
	cs.最小化按钮 = true;
	cs.边框 = 窗口边框::普通可调边框;
	窗口::创建(cs);

	this->完毕(模态);
}

void __启动窗口::完毕(bool 模态)
{
	SciterUI::引擎参数 cs;
#ifdef _DEBUG
	cs.文件_html = "index.html";
#else
	cs.内存_zip = R::htmZip;
#endif

	st.绑定(cs, this);
	dom = st.取文档模型();
	窗口::完毕(模态);
}
