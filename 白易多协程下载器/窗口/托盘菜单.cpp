#include <BEMod.h>

struct _托盘菜单 : 窗口
{
	SciterDom dom;

	void 事件_创建本体()
	{
		SciterUI::参数 cs;
#ifdef _DEBUG
		cs.文件_html = "tray_menu.html";
#else
		SciterZip z;
		if (z.打开(R::htmZip)) {
			Bytes b = z.读取成员("tray_menu.html");
			if (b) {
				cs.内存_zip = R::htmZip;
				cs.内存_html = StrU8((const char*)b.buf, b.size);
				cs.内存_url = "file:///tray_menu.html";
			}
		}
#endif
		st.绑定(cs, this);
		dom = st.取文档模型();
		_g_wndCount--; // 弹出层窗口不计入全局生命周期计数

		窗口_添加扩展风格(窗口句柄, WS_EX_TOOLWINDOW);
	}

	LRESULT 挂接消息(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) override
	{
		if (msg == WM_ACTIVATE && LOWORD(wParam) == WA_INACTIVE) {
			可视_(false);
		}
		return 窗口::挂接消息(hwnd, msg, wParam, lParam);
	}

	virtual void 弹出(可空<int> screenX = 空, 可空<int> screenY = 空)
	{
		POINT pt;
		GetCursorPos(&pt);
		int sx = screenX.OR(pt.x);
		int sy = screenY.OR(pt.y);

		POINT curPt = { sx, sy };
		HMONITOR hMon = MonitorFromPoint(curPt, MONITOR_DEFAULTTONEAREST);
		MONITORINFO mi = { sizeof(mi) };
		GetMonitorInfoW(hMon, &mi);
		RECT rcMon = mi.rcMonitor;

		int menuW = dpi(164);
		int menuH = dpi(178);

		int x = sx;
		if (x + menuW > rcMon.right) {
			x = sx - menuW;
		}
		if (x < rcMon.left) {
			x = rcMon.left;
		}

		int screenMidY = (rcMon.top + rcMon.bottom) / 2;
		int y = (sy >= screenMidY) ? (sy - menuH) : sy;
		if (y + menuH > rcMon.bottom) y = rcMon.bottom - menuH;
		if (y < rcMon.top) y = rcMon.top;

		dom.调用JS函数_("resetMenuHover");
		SetWindowPos(窗口句柄, HWND_TOPMOST, x, y, menuW, menuH, SWP_SHOWWINDOW);
		SetForegroundWindow(窗口句柄);
	}

#pragma region 组件成员
	SciterUI st;
#pragma endregion
	void 载入(窗口* 父窗 = 0, bool 模态 = 0);
	void 完毕(bool 模态 = 0);
} 托盘菜单;
