#pragma once
#include <BEMod.h>

enum class 完成后动作 : int
{
	无 = 0,
	关机 = 1,
	睡眠 = 2,
	退出 = 3
};

enum class 计划动作 : int
{
	开始全部任务 = 0,
	暂停全部任务 = 1,
	关机 = 2,
	睡眠 = 3,
	退出 = 4
};

struct 计划任务项
{
	int64    id = 0;
	int64    triggerAt = 0;
	计划动作 action = 计划动作::开始全部任务;
};

struct 计划任务管理器
{
	完成后动作          m_afterDoneAction = 完成后动作::无;
	Arraybe<计划任务项> m_schedules;
	int64               m_nextSchedId = 1;
	LONG                m_timerId = -1;
	bool                m_timerActive = false;
	bool                m_stopped = false;

	be::function<void()> m_onStartAll;
	be::function<void()> m_onPauseAll;
	be::function<void()> m_onQuit;
	be::function<void()> m_onChanged;

	void 置回调(
		be::function<void()> 开始全部,
		be::function<void()> 暂停全部,
		be::function<void()> 安全退出,
		be::function<void()> 状态变化)
	{
		m_onStartAll = be::move(开始全部);
		m_onPauseAll = be::move(暂停全部);
		m_onQuit = be::move(安全退出);
		m_onChanged = be::move(状态变化);
	}

	void 停止()
	{
		m_stopped = true;
		if (m_timerActive) {
			UI_异步投递取消(m_timerId);
			m_timerActive = false;
			m_timerId = -1;
		}
	}

	int 取完成后动作() const
	{
		return (int)m_afterDoneAction;
	}

	void 置完成后动作(int act)
	{
		if (act < 0 || act > 3) act = 0;
		m_afterDoneAction = (完成后动作)act;
	}

	bool 添加(int64 secs, int act)
	{
		if (secs <= 0 || act < 0 || act > 4) return false;
		计划任务项 item;
		item.id = m_nextSchedId++;
		item.triggerAt = 取现行时间().取时间戳() + secs;
		item.action = (计划动作)act;
		m_schedules.push(item);
		_调度定时器();
		return true;
	}

	void 删除(int64 sid)
	{
		for (int i = 0; i < m_schedules.count; ++i) {
			if (m_schedules[i].id == sid) {
				删除成员(m_schedules, i, 1);
				break;
			}
		}
	}

	SciterObj 序列化() const
	{
		SciterObj arr(T_ARRAY);
		int64 nowSec = 取现行时间().取时间戳();
		for (int i = 0; i < m_schedules.count; ++i) {
			int64 rem = m_schedules[i].triggerAt - nowSec;
			if (rem < 0) rem = 0;
			SciterObj item(T_MAP);
			item.置属性("id", (double)m_schedules[i].id);
			item.置属性("remainSec", (double)rem);
			item.置属性("action", (int)m_schedules[i].action);
			arr.加入成员(item);
		}
		return arr;
	}

	void 检查完成后动作(bool 仍有活动任务)
	{
		if (m_stopped || m_afterDoneAction == 完成后动作::无 || 仍有活动任务) return;
		完成后动作 act = m_afterDoneAction;
		m_afterDoneAction = 完成后动作::无;
		if (m_onChanged) m_onChanged();
		if (act == 完成后动作::关机) {
			执行系统关机();
		} else if (act == 完成后动作::睡眠) {
			执行系统睡眠();
		} else if (act == 完成后动作::退出) {
			if (m_onQuit) m_onQuit();
		}
	}

	static void 执行系统关机()
	{
		HANDLE hToken = NULL;
		if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &hToken)) {
			TOKEN_PRIVILEGES tkp = {};
			if (LookupPrivilegeValueW(NULL, L"SeShutdownPrivilege", &tkp.Privileges[0].Luid)) {
				tkp.PrivilegeCount = 1;
				tkp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
				AdjustTokenPrivileges(hToken, FALSE, &tkp, 0, NULL, NULL);
			}
			CloseHandle(hToken);
		}
		ExitWindowsEx(EWX_SHUTDOWN | EWX_POWEROFF | EWX_FORCEIFHUNG, 0);
	}

	static void 执行系统睡眠()
	{
		HMODULE hPowr = LoadLibraryW(L"powrprof.dll");
		if (hPowr) {
			using FN_SetSuspendState = BOOLEAN(WINAPI*)(BOOLEAN, BOOLEAN, BOOLEAN);
			auto fn = (FN_SetSuspendState)GetProcAddress(hPowr, "SetSuspendState");
			if (fn) {
				fn(FALSE, FALSE, FALSE);
			}
			FreeLibrary(hPowr);
		}
	}

private:
	void _调度定时器()
	{
		if (m_stopped || m_timerActive || m_schedules.count == 0) return;
		m_timerActive = true;
		m_timerId = UI_异步投递([this]() {
			m_timerActive = false;
			m_timerId = -1;
			if (m_stopped) return;

			int64 nowSec = 取现行时间().取时间戳();
			Arraybe<计划动作> toRun;
			for (int i = m_schedules.count - 1; i >= 0; --i) {
				if (m_schedules[i].triggerAt <= nowSec) {
					toRun.push(m_schedules[i].action);
					删除成员(m_schedules, i, 1);
				}
			}
			for (int i = toRun.count - 1; i >= 0; --i) {
				计划动作 act = toRun[i];
				if (act == 计划动作::开始全部任务) {
					if (m_onStartAll) m_onStartAll();
				} else if (act == 计划动作::暂停全部任务) {
					if (m_onPauseAll) m_onPauseAll();
				} else if (act == 计划动作::关机) {
					执行系统关机();
				} else if (act == 计划动作::睡眠) {
					执行系统睡眠();
				} else if (act == 计划动作::退出) {
					if (m_onQuit) m_onQuit();
					return;
				}
			}
			if (toRun.count > 0 && m_onChanged) {
				m_onChanged();
			}
			if (m_schedules.count > 0 && !m_stopped) {
				_调度定时器();
			}
		}, 1000);
	}
};
