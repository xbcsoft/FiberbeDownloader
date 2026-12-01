#pragma once
#include "_启动窗口.hpp"

struct __启动窗口 : 窗口
{
	SciterDom           dom;
	下载器设置          m_cfg;
	Arraybe<下载任务*>  m_downloadingList;
	Arraybe<下载任务*>  m_completedList;
	Arraybe<下载任务*>  m_trashList;
	int64               m_nextId = 1;
	bool                m_quitting = false;
	DWORD               m_lastSaveTick = 0;
	计划任务管理器      m_scheduler;
	LONG                m_progressTimerId = -1;
	bool                m_progressTimerActive = false;

	Arraybe<下载任务*>& _取分类列表(任务分类 cat);

	static unsigned _分类掩码(任务分类 cat);

	static int _取状态排序权重(任务状态 st);

	int _比较任务(下载任务* a, 下载任务* b, 任务分类 cat);

	void _排序分类列表(任务分类 cat);

	void _从所属列表移除(下载任务* t);

	void _添加任务到列表(下载任务* t);

	void _移动任务分类(下载任务* t, 任务分类 targetCat);

	void _加载设置();

	virtual void _保存设置();

	static constexpr int kTaskFileMagic = 0x4245444C; // "BEDL"

	void _保存任务列表();

	void _加载任务列表();

	下载任务* _查找任务(int64 id);

	bool _路径是否被其他任务占用(c_StrA fullPath, int64 selfId);

	void _删除同名任务与文件(c_StrA fullPath, int64 selfId);

	StrA _确保不重名文件名(c_StrA dir, c_StrA baseName, int64 selfId);

	static SciterObj _返回结果(bool ok, c_StrA msg = "", bool cancelled = false);

	virtual SciterObj _构建设置对象();

	SciterObj _序列化单个任务对象(下载任务* t);

	SciterObj _序列化分类列表对象(任务分类 cat);

	int64 _计算总速度();

	SciterObj _构建状态对象(unsigned mask);

	SciterObj _构建活跃进度对象();

	virtual void _立即刷新界面(unsigned mask);

	void _停止进度定时器();

	void _启动进度定时器();

	int _取当前活动下载数();

	void _清理任务下载句柄(下载任务* t, bool deleteFile = false);

	void _启动单个任务内部(下载任务* t);

	virtual void _调度队列();

	void _请求开始任务(下载任务* t);

	void _暂停任务(下载任务* t);

	void _移入垃圾箱(下载任务* t);

	void _还原任务(下载任务* t);

	void _彻底删除任务(下载任务* t, bool deleteLocalFile);

	void _开始全部任务();

	void _暂停全部任务();

	void _显示主界面(bool openNewTaskModal = false);

	void _执行安全退出();

	void 绑定JS桥接();

	void 事件_创建本体();

	void 事件_创建完毕();

	void 事件_托盘(int 操作类型);

	bool 事件_被关闭();

	void 事件_被销毁();

	LRESULT 挂接消息(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) override;

#pragma region 组件成员
	struct _st : SciterUI {

	} st;
#pragma endregion
	void 载入(窗口* 父窗 = 0, bool 模态 = 0);
	void 完毕(bool 模态 = 0);
}; extern __启动窗口 _启动窗口;
