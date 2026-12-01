#include <BEMod.h>
#include "_启动窗口.h"

struct _设置窗口 : 窗口
{
	SciterDom dom;

	void 绑定JS桥接()
	{
		dom.注入JS函数("nativeGetSettings", [this](SciterObj&) -> SciterObj {
			return _启动窗口._构建设置对象();
		});

		dom.注入JS函数("nativeBrowseDir", [this](SciterObj& arg) -> SciterObj {
			StrA cur = (StrU8)arg;
			if (!cur) cur = _启动窗口.m_cfg.defaultDir;
			StrX chosen = 浏览文件夹Ex(L"选择默认下载目录", U8toW(cur), 窗口句柄);
			if (!chosen) return "";
			return 路径_保证去尾((StrA)chosen);
		});

		dom.注入JS函数("nativeApplySettings", [this](SciterObj& arg) -> SciterObj {
			StrA dir = 删首尾空((StrU8)arg.取属性("defaultDir"));
			if (dir) {
				_启动窗口.m_cfg.defaultDir = 路径_保证去尾(dir);
				创建目录Ex(_启动窗口.m_cfg.defaultDir);
			}
			int wc = (int)arg.取属性("workerCount");
			if (wc < 1) wc = 1;
			if (wc > 16) wc = 16;
			_启动窗口.m_cfg.workerCount = wc;

			int mc = (int)arg.取属性("maxConcurrent");
			if (mc < 0) mc = 0;
			if (mc > 20) mc = 20;
			int oldMc = (int)_启动窗口.m_cfg.maxConcurrent;
			_启动窗口.m_cfg.maxConcurrent = (并发模式)mc;

			int csKB = (int)arg.取属性("chunkSizeKB");
			if (csKB < 64) csKB = 64;
			if (csKB > 4096) csKB = 4096;
			_启动窗口.m_cfg.chunkSizeKB = csKB;

			int mr = (int)arg.取属性("maxRetries");
			if (mr < 0) mr = 0;
			if (mr > 20) mr = 20;
			_启动窗口.m_cfg.maxRetries = mr;

			_启动窗口.m_cfg.closeToTray = (bool)arg.取属性("closeToTray");

			_启动窗口._保存设置();
			if (mc != oldMc) {
				_启动窗口._调度队列();
			}
			_启动窗口._立即刷新界面(mc != oldMc ? (刷新_配置 | 刷新_下载中) : 刷新_配置);
			销毁();
			return true;
		});

		dom.注入JS函数("nativeCloseSettings", [this](SciterObj&) -> SciterObj {
			销毁();
			return true;
		});
	}

	void 事件_创建完毕()
	{
		绑定JS桥接();
		dom.调用JS函数_("loadSettingsData", _启动窗口._构建设置对象());
	}

#pragma region 组件成员
	struct _st : SciterUI {

	} st;
#pragma endregion
	void 载入(窗口* 父窗 = 0, bool 模态 = 0);
	void 完毕(bool 模态 = 0);
} 设置窗口;
