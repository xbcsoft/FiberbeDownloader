#include "_启动窗口.hpp"
#include "托盘菜单.h"
#include "设置窗口.h"
#include "关于窗口.h"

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

	Arraybe<下载任务*>& _取分类列表(任务分类 cat)
	{
		if (cat == 任务分类::已完成) return m_completedList;
		if (cat == 任务分类::垃圾箱) return m_trashList;
		return m_downloadingList;
	}

	static unsigned _分类掩码(任务分类 cat)
	{
		int idx = (int)cat;
		return (idx >= 0 && idx < 3) ? (1u << idx) : 刷新_下载中;
	}

	static int _取状态排序权重(任务状态 st)
	{
		switch (st) {
		case 任务状态::正在下载: return 0;
		case 任务状态::正在连接: return 1;
		case 任务状态::等待中:   return 2;
		case 任务状态::已暂停:   return 3;
		case 任务状态::下载失败: return 4;
		case 任务状态::已完成:   return 5;
		default:                 return 9;
		}
	}

	int _比较任务(下载任务* a, 下载任务* b, 任务分类 cat)
	{
		int cIdx = (int)cat;
		if (cIdx < 0 || cIdx > 2) cIdx = 0;
		排序字段 field = m_cfg.sortField[cIdx];
		bool asc = m_cfg.sortAsc[cIdx];

		int cmp = 0;
		if (field == 排序字段::默认) {
			cmp = (a->id < b->id) ? -1 : ((a->id > b->id) ? 1 : 0);
		} else {
			if (field == 排序字段::按时间) {
				auto getTime = [cat](下载任务* t) -> int64 {
					if (cat == 任务分类::已完成 && t->finishTime > 0) return t->finishTime;
					if (cat == 任务分类::垃圾箱 && t->trashTime > 0) return t->trashTime;
					return t->createTime;
				};
				int64 ta = getTime(a), tb = getTime(b);
				cmp = (ta < tb) ? -1 : ((ta > tb) ? 1 : 0);
			} else if (field == 排序字段::按类型) {
				StrA ea = 到小写(路径_取后缀(a->fileName, false));
				StrA eb = 到小写(路径_取后缀(b->fileName, false));
				cmp = _stricmp(ea ? (const char*)ea : "", eb ? (const char*)eb : "");
			} else if (field == 排序字段::按文件名) {
				cmp = _stricmp(a->fileName ? (const char*)a->fileName : "", b->fileName ? (const char*)b->fileName : "");
			} else if (field == 排序字段::按文件大小) {
				cmp = (a->totalSize < b->totalSize) ? -1 : ((a->totalSize > b->totalSize) ? 1 : 0);
			} else if (field == 排序字段::按状态) {
				cmp = _取状态排序权重(a->state) - _取状态排序权重(b->state);
			} else if (field == 排序字段::按进度) {
				cmp = a->取进度() - b->取进度();
			}
			if (cmp == 0) {
				cmp = (a->id < b->id) ? -1 : ((a->id > b->id) ? 1 : 0);
			}
		}
		return asc ? cmp : -cmp;
	}

	void _排序分类列表(任务分类 cat)
	{
		Arraybe<下载任务*>& list = _取分类列表(cat);
		if (list.count <= 1) return;
		// 插入排序：列表大部分时间接近有序，且稳定保序
		for (int i = 1; i < list.count; ++i) {
			下载任务* key = list[i];
			int j = i - 1;
			while (j >= 0 && _比较任务(list[j], key, cat) > 0) {
				list[j + 1] = list[j];
				--j;
			}
			list[j + 1] = key;
		}
	}

	void _从所属列表移除(下载任务* t)
	{
		if (t) 数组_删除元素值成员(_取分类列表(t->category), t);
	}

	void _添加任务到列表(下载任务* t)
	{
		if (!t) return;
		int catVal = (int)t->category;
		if (catVal < 0 || catVal > 2) {
			t->category = 任务分类::正在下载;
		}
		_取分类列表(t->category).push(t);
	}

	void _移动任务分类(下载任务* t, 任务分类 targetCat)
	{
		if (!t || t->category == targetCat) return;
		_从所属列表移除(t);
		t->category = targetCat;
		_取分类列表(targetCat).push(t);
	}

	void _加载设置()
	{
		StrA defDlDir = 取运行目录() + "\\Downloads";
		m_cfg.defaultDir = 读配置项(g_配置文件路径, "General", "DefaultDir", defDlDir);
		if (!m_cfg.defaultDir) m_cfg.defaultDir = defDlDir;
		m_cfg.workerCount = 到整数(读配置项(g_配置文件路径, "General", "WorkerCount", "4"));
		if (m_cfg.workerCount < 1) m_cfg.workerCount = 1;
		if (m_cfg.workerCount > 16) m_cfg.workerCount = 16;

		int mc = 到整数(读配置项(g_配置文件路径, "General", "MaxConcurrent", "0"));
		if (mc < 0) mc = 0;
		if (mc > 10) mc = 10;
		m_cfg.maxConcurrent = (并发模式)mc;

		m_cfg.chunkSizeKB = 到整数(读配置项(g_配置文件路径, "General", "ChunkSizeKB", "512"));
		if (m_cfg.chunkSizeKB < 64) m_cfg.chunkSizeKB = 64;
		if (m_cfg.chunkSizeKB > 4096) m_cfg.chunkSizeKB = 4096;

		m_cfg.maxRetries = 到整数(读配置项(g_配置文件路径, "General", "MaxRetries", "5"));
		if (m_cfg.maxRetries < 0) m_cfg.maxRetries = 0;
		if (m_cfg.maxRetries > 20) m_cfg.maxRetries = 20;

		m_cfg.closeToTray = 到整数(读配置项(g_配置文件路径, "General", "CloseToTray", "1")) != 0;
		for (int c = 0; c < 3; ++c) {
			StrA defSf = (c == 0) ? 读配置项(g_配置文件路径, "UI", "SortField", "0") : StrA("0");
			StrA defSa = (c == 0) ? 读配置项(g_配置文件路径, "UI", "SortAsc", "1") : StrA("1");
			int sf = 到整数(读配置项(g_配置文件路径, "UI", "SortField" + 到文本(c), defSf));
			if (sf < (int)排序字段::默认 || sf > (int)排序字段::按进度) sf = (int)排序字段::默认;
			m_cfg.sortField[c] = (排序字段)sf;
			m_cfg.sortAsc[c] = 到整数(读配置项(g_配置文件路径, "UI", "SortAsc" + 到文本(c), defSa)) != 0;
		}
	}

	virtual void _保存设置()
	{
		写配置项(g_配置文件路径, "General", "DefaultDir", m_cfg.defaultDir);
		写配置项(g_配置文件路径, "General", "WorkerCount", 到文本(m_cfg.workerCount));
		写配置项(g_配置文件路径, "General", "MaxConcurrent", 到文本((int)m_cfg.maxConcurrent));
		写配置项(g_配置文件路径, "General", "ChunkSizeKB", 到文本(m_cfg.chunkSizeKB));
		写配置项(g_配置文件路径, "General", "MaxRetries", 到文本(m_cfg.maxRetries));
		写配置项(g_配置文件路径, "General", "CloseToTray", m_cfg.closeToTray ? "1" : "0");
		for (int c = 0; c < 3; ++c) {
			写配置项(g_配置文件路径, "UI", "SortField" + 到文本(c), 到文本((int)m_cfg.sortField[c]));
			写配置项(g_配置文件路径, "UI", "SortAsc" + 到文本(c), m_cfg.sortAsc[c] ? "1" : "0");
		}
	}

	static constexpr int kTaskFileMagic = 0x4245444C; // "BEDL"

	void _保存任务列表()
	{
		Arraybe<Bytes> blobs;
		Arraybe<下载任务*>* lists[3] = { &m_downloadingList, &m_completedList, &m_trashList };
		for (int c = 0; c < 3; ++c) {
			Arraybe<下载任务*>& list = *lists[c];
			for (int i = 0; i < list.count; ++i) {
				下载任务* t = list[i];
				任务状态 persistState = t->state;
				if (persistState == 任务状态::等待中 || persistState == 任务状态::正在连接 || persistState == 任务状态::正在下载) {
					persistState = 任务状态::已暂停; // 重启后默认恢复为暂停态
				}
				int cat = (int)t->category, prevCat = (int)t->prevCategory, st = (int)persistState;
				blobs.push(FB(t->id, t->url, t->fileName, t->saveDir,
					cat, prevCat, st, t->totalSize, t->downloadedSize,
					t->createTime, t->finishTime, t->trashTime, t->workerCount, t->dupResolved, t->errorMsg));
			}
		}
		int magic = kTaskFileMagic;
		写到文件(g_任务文件路径, FB(magic, m_nextId, blobs));
		m_lastSaveTick = timeGetTime();
	}

	void _加载任务列表()
	{
		Bytes raw = 读入文件(g_任务文件路径);
		if (!raw || raw.size < 20 || *(int*)raw.buf != 3 || gFBi(raw.buf, 0) != kTaskFileMagic) return;

		int magic = 0;
		int64 savedNextId = 1;
		Arraybe<Bytes> blobs;
		deFB(raw, magic, savedNextId, blobs);
		if (savedNextId > m_nextId) m_nextId = savedNextId;

		int64 maxId = 0;
		for (int i = 0; i < blobs.count; ++i) {
			auto* t = new 下载任务();
			int cat = 0, prevCat = 0, st = (int)任务状态::已暂停;
			deFB(blobs[i], t->id, t->url, t->fileName, t->saveDir,
				cat, prevCat, st, t->totalSize, t->downloadedSize,
				t->createTime, t->finishTime, t->trashTime, t->workerCount, t->dupResolved, t->errorMsg);
			t->category = (任务分类)cat;
			t->prevCategory = (任务分类)prevCat;
			t->state = (任务状态)st;
			if (t->id <= 0) t->id = m_nextId++;
			if (t->id > maxId) maxId = t->id;
			if (t->state == 任务状态::等待中 || t->state == 任务状态::正在连接 || t->state == 任务状态::正在下载) {
				t->state = 任务状态::已暂停;
			}
			if (t->state != 任务状态::已完成 && t->dupResolved) {
				int64 diskSz = UI多协程下载::取断点大小(t->取完整路径());
				if (diskSz >= 0) {
					t->downloadedSize = diskSz;
				}
			}
			_添加任务到列表(t);
		}
		if (maxId >= m_nextId) m_nextId = maxId + 1;
	}

	下载任务* _查找任务(int64 id)
	{
		// 高频下载回调优先查找正在下载列表
		Arraybe<下载任务*>* lists[3] = { &m_downloadingList, &m_completedList, &m_trashList };
		for (int c = 0; c < 3; ++c) {
			Arraybe<下载任务*>& list = *lists[c];
			for (int i = 0; i < list.count; ++i) {
				if (list[i]->id == id) return list[i];
			}
		}
		return nullptr;
	}

	bool _路径是否被其他任务占用(c_StrA fullPath, int64 selfId)
	{
		StrA lowTarget = 到小写(fullPath);
		Arraybe<下载任务*>* lists[3] = { &m_downloadingList, &m_completedList, &m_trashList };
		for (int c = 0; c < 3; ++c) {
			Arraybe<下载任务*>& list = *lists[c];
			for (int i = 0; i < list.count; ++i) {
				下载任务* other = list[i];
				if (other->id == selfId) continue;
				StrA otherPath = other->取完整路径();
				if (otherPath && 到小写(otherPath) == lowTarget) {
					return true;
				}
			}
		}
		return false;
	}

	void _删除同名任务与文件(c_StrA fullPath, int64 selfId)
	{
		StrA lowTarget = 到小写(fullPath);
		Arraybe<下载任务*> toRemove;
		Arraybe<下载任务*>* lists[3] = { &m_downloadingList, &m_completedList, &m_trashList };
		for (int c = 0; c < 3; ++c) {
			Arraybe<下载任务*>& list = *lists[c];
			for (int i = 0; i < list.count; ++i) {
				下载任务* other = list[i];
				if (other->id == selfId) continue;
				StrA otherPath = other->取完整路径();
				if (otherPath && 到小写(otherPath) == lowTarget) {
					toRemove.push(other);
				}
			}
		}
		for (int i = 0; i < toRemove.count; ++i) {
			_彻底删除任务(toRemove[i], true);
		}
		UI多协程下载::删除关联文件(fullPath);
	}

	StrA _确保不重名文件名(c_StrA dir, c_StrA baseName, int64 selfId)
	{
		StrA cleanDir = 路径_保证去尾(dir ? dir : m_cfg.defaultDir);
		if (!cleanDir) cleanDir = 取运行目录() + "\\Downloads";
		StrA candidateName = baseName ? baseName : StrA("download.bin");
		StrA candidatePath = cleanDir + "\\" + candidateName;
		if (!_路径是否被其他任务占用(candidatePath, selfId) && !UI多协程下载::目标是否存在(candidatePath)) {
			return candidateName;
		}
		StrA stem = 路径_去后缀(candidateName);
		StrA ext = 路径_取后缀(candidateName, true);
		for (int idx = 1; idx < 10000; ++idx) {
			StrA tryName = stem + " (" + 到文本(idx) + ")" + ext;
			StrA tryPath = cleanDir + "\\" + tryName;
			if (!_路径是否被其他任务占用(tryPath, selfId) && !UI多协程下载::目标是否存在(tryPath)) {
				return tryName;
			}
		}
		return candidateName;
	}

	static SciterObj _返回结果(bool ok, c_StrA msg = "", bool cancelled = false)
	{
		SciterObj res(T_MAP);
		res.置属性("ok", ok);
		if (msg) res.置属性("msg", msg);
		if (cancelled) res.置属性("cancelled", true);
		return res;
	}

	virtual SciterObj _构建设置对象()
	{
		SciterObj obj(T_MAP);
		obj.置属性("defaultDir", m_cfg.defaultDir);
		obj.置属性("workerCount", m_cfg.workerCount);
		obj.置属性("maxConcurrent", (int)m_cfg.maxConcurrent);
		obj.置属性("chunkSizeKB", m_cfg.chunkSizeKB);
		obj.置属性("maxRetries", m_cfg.maxRetries);
		obj.置属性("closeToTray", m_cfg.closeToTray);

		SciterObj sortFields(T_ARRAY);
		SciterObj sortAscs(T_ARRAY);
		for (int i = 0; i < 3; ++i) {
			sortFields.加入成员((int)m_cfg.sortField[i]);
			sortAscs.加入成员(m_cfg.sortAsc[i]);
		}
		obj.置属性("sortFields", sortFields);
		obj.置属性("sortAscs", sortAscs);
		return obj;
	}

	SciterObj _序列化单个任务对象(下载任务* t)
	{
		SciterObj obj(T_MAP);
		obj.置属性("id", (double)t->id);
		obj.置属性("url", t->url);
		obj.置属性("fileName", t->fileName);
		obj.置属性("saveDir", t->saveDir);
		obj.置属性("category", (int)t->category);
		obj.置属性("state", (int)t->state);
		obj.置属性("totalSize", (double)t->totalSize);
		obj.置属性("downloadedSize", (double)t->downloadedSize);
		obj.置属性("speed", (double)t->取速度());
		obj.置属性("progress", t->取进度());
		obj.置属性("createTime", (double)t->createTime);
		obj.置属性("finishTime", (double)t->finishTime);
		obj.置属性("trashTime", (double)t->trashTime);
		obj.置属性("errorMsg", t->errorMsg);
		return obj;
	}

	SciterObj _序列化分类列表对象(任务分类 cat)
	{
		Arraybe<下载任务*>& list = _取分类列表(cat);
		SciterObj arr(T_ARRAY);
		for (int i = 0; i < list.count; ++i) {
			arr.加入成员(_序列化单个任务对象(list[i]));
		}
		return arr;
	}

	int64 _计算总速度()
	{
		int64 totalSpeed = 0;
		for (int i = 0; i < m_downloadingList.count; ++i) {
			totalSpeed += m_downloadingList[i]->取速度();
		}
		return totalSpeed;
	}

	SciterObj _构建状态对象(unsigned mask)
	{
		SciterObj obj(T_MAP);
		if (mask & 刷新_配置) {
			obj.置属性("settings", _构建设置对象());
			obj.置属性("afterDoneAction", m_scheduler.取完成后动作());
			obj.置属性("schedules", m_scheduler.序列化());
		}
		unsigned listMask = mask & (刷新_下载中 | 刷新_已完成 | 刷新_垃圾箱);
		if (listMask) {
			SciterObj lists(T_MAP);
			for (int c = 0; c < 3; ++c) {
				if (listMask & (1u << c)) {
					任务分类 cat = (任务分类)c;
					_排序分类列表(cat);
					lists.置属性(到文本(c), _序列化分类列表对象(cat));
				}
			}
			obj.置属性("lists", lists);
		}
		obj.置属性("totalSpeed", (double)_计算总速度());
		return obj;
	}

	SciterObj _构建活跃进度对象()
	{
		DWORD now = timeGetTime();
		int64 totalSpeed = 0;
		bool anyDownloading = false;
		SciterObj items(T_ARRAY);
		for (int i = 0; i < m_downloadingList.count; ++i) {
			下载任务* t = m_downloadingList[i];
			int64 spd = 0;
			if (t->dl && t->state == 任务状态::正在下载) {
				anyDownloading = true;
				t->dl->刷新进度采样(now);
				int64 total = t->dl->取_文件大小();
				if (total > 0) t->totalSize = total;
				t->downloadedSize = t->dl->取_已下载大小();
				spd = t->取速度();
				totalSpeed += spd;
			}
			if (t->state == 任务状态::正在连接 || t->state == 任务状态::正在下载) {
				SciterObj it(T_MAP);
				it.置属性("idx", i);
				it.置属性("id", (double)t->id);
				it.置属性("state", (int)t->state);
				it.置属性("progress", t->取进度());
				it.置属性("totalSize", (double)t->totalSize);
				it.置属性("downloadedSize", (double)t->downloadedSize);
				it.置属性("speed", (double)spd);
				it.置属性("fileName", t->fileName);
				items.加入成员(it);
			}
		}
		if (anyDownloading && now - m_lastSaveTick > 5000) {
			_保存任务列表();
		}
		SciterObj res(T_MAP);
		res.置属性("totalSpeed", (double)totalSpeed);
		res.置属性("items", items);
		return res;
	}

	virtual void _立即刷新界面(unsigned mask)
	{
		if (!dom.ctx || m_quitting || mask == 刷新_无) return;

		if (mask & 刷新_全部) {
			dom.调用JS函数_("onAppStateSync", _构建状态对象(mask));
		} else if (mask & 刷新_进度) {
			dom.调用JS函数_("onDownloadProgressSync", _构建活跃进度对象());
		}
	}

	void _停止进度定时器()
	{
		if (m_progressTimerActive) {
			UI_异步投递取消(m_progressTimerId);
			m_progressTimerActive = false;
			m_progressTimerId = -1;
		}
	}

	void _启动进度定时器()
	{
		if (m_progressTimerActive || m_quitting) return;
		m_progressTimerActive = true;
		m_progressTimerId = UI_异步投递([this]() {
			m_progressTimerActive = false;
			m_progressTimerId = -1;
			if (m_quitting || _取当前活动下载数() == 0) return;
			_立即刷新界面(刷新_进度);
			if (_取当前活动下载数() > 0) {
				_启动进度定时器();
			}
		}, 500);
	}

	int _取当前活动下载数()
	{
		int active = 0;
		for (int i = 0; i < m_downloadingList.count; ++i) {
			下载任务* t = m_downloadingList[i];
			if (t->state == 任务状态::正在连接 || t->state == 任务状态::正在下载) {
				++active;
			}
		}
		return active;
	}

	void _清理任务下载句柄(下载任务* t, bool deleteFile = false)
	{
		if (!t) return;
		if (t->dl) {
			UI多协程下载* oldDl = t->dl;
			t->dl = nullptr;
			UI多协程下载::异步销毁(oldDl, deleteFile);
		} else if (deleteFile) {
			StrA diskPath = t->取磁盘路径();
			if (diskPath && 文件是否存在(diskPath)) {
				删除文件(diskPath);
			}
		}
	}

	void _启动单个任务内部(下载任务* t)
	{
		if (!t || t->category != 任务分类::正在下载) return;

		_清理任务下载句柄(t, false);

		t->runGen++;
		uint64 gen = t->runGen;
		int64 tid = t->id;
		t->state = 任务状态::正在连接;
		t->errorMsg = "";
		t->workerCount = m_cfg.workerCount;
		if (!t->saveDir) t->saveDir = m_cfg.defaultDir;
		创建目录Ex(t->saveDir);

		// 若文件名已最终确定（断点续传或用户已处理重名）则沿用；首次下载留空以支持服务端 Content-Disposition 文件名
		StrA passFullPath = t->dupResolved ? t->取完整路径() : StrA("");
		StrA passFileName = t->dupResolved ? t->fileName : StrA("");

		auto* dl = new UI多协程下载();
		dl->置_下载参数((int64)m_cfg.chunkSizeKB * 1024, 500, m_cfg.maxRetries);
		dl->置_外部进度驱动(true);
		t->dl = dl;

		bool posted = dl->初始化(
			t->url,
			nullptr,
			"",
			"",
			true,
			[this, tid, gen, passFileName, passFullPath](bool ok) {
			下载任务* task = _查找任务(tid);
			if (!task || task->runGen != gen || !task->dl) {
				return;
			}
			if (task->state != 任务状态::正在连接) {
				_清理任务下载句柄(task, false);
				return;
			}
			if (!ok) {
				task->state = 任务状态::下载失败;
				task->errorMsg = "连接服务器失败";
				_清理任务下载句柄(task, false);
				_保存任务列表();
				_调度队列();
				_立即刷新界面(刷新_下载中);
				return;
			}

			int64 probedSize = task->dl->取_文件大小();
			if (probedSize > 0) task->totalSize = probedSize;
			if (!task->dupResolved) {
				StrA probedName = task->dl->取_文件名称();
				if (probedName) {
					task->fileName = probedName;
					StrA probedPath = task->取完整路径();
					if (_路径是否被其他任务占用(probedPath, task->id) || UI多协程下载::目标是否存在(probedPath)) {
						// 链接不同但服务端解析出的最终文件名与本地已有文件/任务重名：立即中断本次落盘并弹出确认模态框
						task->state = 任务状态::已暂停;
						_清理任务下载句柄(task, false);
						_保存任务列表();
						_调度队列();
						_立即刷新界面(刷新_下载中);
						if (dom.ctx && !m_quitting) {
							SciterObj payload(T_MAP);
							payload.置属性("id", (double)task->id);
							payload.置属性("fileName", probedName);
							dom.调用JS函数_("onAsyncDuplicateDetected", payload);
						}
						return;
					}
				}
				task->dupResolved = true;
			}

			task->state = 任务状态::正在下载;
			int startRet = task->dl->开始下载(
				task->saveDir,
				passFileName,
				task->workerCount,
				passFullPath,
				[this, tid, gen](int 最终状态) {
				下载任务* doneTask = _查找任务(tid);
				if (!doneTask || doneTask->runGen != gen) return;

				if (doneTask->dl) {
					StrA realName = 路径_取文件名(doneTask->dl->取_文件路径());
					if (realName) doneTask->fileName = realName;
				}

				if (最终状态 == 1) {
					doneTask->state = 任务状态::已完成;
					doneTask->finishTime = 取现行时间().取时间戳();
					if (doneTask->totalSize > 0) {
						doneTask->downloadedSize = doneTask->totalSize;
					}
					doneTask->errorMsg = "";
					_清理任务下载句柄(doneTask, false);
					_移动任务分类(doneTask, 任务分类::已完成);
				} else if (最终状态 == -1024) {
					doneTask->state = 任务状态::已暂停;
					doneTask->errorMsg = "";
					_清理任务下载句柄(doneTask, false);
				} else {
					doneTask->state = 任务状态::下载失败;
					doneTask->errorMsg = (最终状态 == -2) ? "文件写入失败" : "下载中断";
					_清理任务下载句柄(doneTask, false);
				}
				_保存任务列表();
				_调度队列();
				_立即刷新界面(最终状态 == 1 ? (刷新_下载中 | 刷新_已完成) : 刷新_下载中);
				if (最终状态 == 1) {
					m_scheduler.检查完成后动作(_取当前活动下载数() > 0);
				}
			});

			if (startRet != 1) {
				task->state = 任务状态::下载失败;
				task->errorMsg = (startRet == -2) ? "打开本地文件失败" : "启动下载失败";
				_清理任务下载句柄(task, false);
				_保存任务列表();
				_调度队列();
				_立即刷新界面(刷新_下载中);
				return;
			}
			_启动进度定时器();
			_保存任务列表();
			_立即刷新界面(刷新_下载中);
		});

		if (!posted) {
			_清理任务下载句柄(t, false);
			t->state = 任务状态::下载失败;
			t->errorMsg = "添加下载任务失败";
			_保存任务列表();
		}
	}

	virtual void _调度队列()
	{
		if (m_quitting) return;
		if ((int)m_cfg.maxConcurrent <= 0) {
			for (int i = 0; i < m_downloadingList.count; ++i) {
				下载任务* t = m_downloadingList[i];
				if (t->state == 任务状态::等待中) {
					_启动单个任务内部(t);
				}
			}
			return;
		}

		int active = _取当前活动下载数();
		for (int i = 0; i < m_downloadingList.count && active < (int)m_cfg.maxConcurrent; ++i) {
			下载任务* t = m_downloadingList[i];
			if (t->state == 任务状态::等待中) {
				_启动单个任务内部(t);
				++active;
			}
		}
	}

	void _请求开始任务(下载任务* t)
	{
		if (!t || t->category != 任务分类::正在下载) return;
		if (t->state == 任务状态::等待中 || t->state == 任务状态::正在连接 || t->state == 任务状态::正在下载 || t->state == 任务状态::已完成) return;

		if ((int)m_cfg.maxConcurrent > 0 && _取当前活动下载数() >= (int)m_cfg.maxConcurrent) {
			t->state = 任务状态::等待中;
			t->errorMsg = "";
			return;
		}
		_启动单个任务内部(t);
	}

	void _暂停任务(下载任务* t)
	{
		if (!t) return;
		if (t->state == 任务状态::已完成) return;
		t->runGen++;
		t->state = 任务状态::已暂停;
		_清理任务下载句柄(t, false);
	}

	void _移入垃圾箱(下载任务* t)
	{
		if (!t || t->category == 任务分类::垃圾箱) return;
		if (t->category == 任务分类::正在下载) {
			_暂停任务(t);
		}
		t->prevCategory = t->category;
		t->trashTime = 取现行时间().取时间戳();
		_移动任务分类(t, 任务分类::垃圾箱);
	}

	void _还原任务(下载任务* t)
	{
		if (!t || t->category != 任务分类::垃圾箱) return;
		任务分类 targetCat = (t->prevCategory == 任务分类::已完成 && t->state == 任务状态::已完成) ? 任务分类::已完成 : 任务分类::正在下载;
		if (targetCat == 任务分类::正在下载 && t->state != 任务状态::已暂停 && t->state != 任务状态::下载失败) {
			t->state = 任务状态::已暂停;
		}
		_移动任务分类(t, targetCat);
	}

	void _彻底删除任务(下载任务* t, bool deleteLocalFile)
	{
		if (!t) return;
		t->runGen++;
		_清理任务下载句柄(t, deleteLocalFile);
		_从所属列表移除(t);
		delete t;
	}

	void _开始全部任务()
	{
		for (int i = 0; i < m_downloadingList.count; ++i) {
			下载任务* t = m_downloadingList[i];
			if (t->state == 任务状态::已暂停 || t->state == 任务状态::下载失败) {
				_请求开始任务(t);
			}
		}
		_保存任务列表();
		_立即刷新界面(刷新_下载中);
	}

	void _暂停全部任务()
	{
		for (int i = 0; i < m_downloadingList.count; ++i) {
			下载任务* t = m_downloadingList[i];
			if (t->state == 任务状态::等待中 || t->state == 任务状态::正在连接 || t->state == 任务状态::正在下载) {
				_暂停任务(t);
			}
		}
		_保存任务列表();
		_立即刷新界面(刷新_下载中);
	}

	void _显示主界面(bool openNewTaskModal = false)
	{
		可视_(true);
		if (位置是否最小化()) {
			位置还原();
		}
		置前台();
		激活(1);
		if (openNewTaskModal && dom.ctx) {
			dom.调用JS函数_("openNewTaskModal");
		}
	}

	void _执行安全退出()
	{
		if (m_quitting) return;
		m_quitting = true;
		_停止进度定时器();
		m_scheduler.停止();
		Arraybe<下载任务*>* lists[3] = { &m_downloadingList, &m_completedList, &m_trashList };
		for (int c = 0; c < 3; ++c) {
			Arraybe<下载任务*>& list = *lists[c];
			for (int i = 0; i < list.count; ++i) {
				下载任务* t = list[i];
				t->runGen++;
				if (t->state == 任务状态::等待中 || t->state == 任务状态::正在连接 || t->state == 任务状态::正在下载) {
					t->state = 任务状态::已暂停;
				}
				_清理任务下载句柄(t, false);
			}
		}
		_保存任务列表();
		_保存设置();
		if (设置窗口.窗口句柄) {
			设置窗口.销毁();
		}
		置托盘图标(NULL);
		销毁();
	}

	void 绑定JS桥接()
	{
		dom.注入JS函数("nativeGetInitState", [this](SciterObj&) -> SciterObj {
			return _构建状态对象(刷新_全部);
		});

		dom.注入JS函数("nativeAddTasks", [this](SciterObj& arg) -> SciterObj {
			StrA urlsText = (StrU8)arg.取属性("urlsText");
			bool startNow = (bool)arg.取属性("startNow");
			StrA dupAction = (StrU8)arg.取属性("dupAction");
			urlsText = 子文本替换(urlsText, "\r\n", "\n");
			urlsText = 子文本替换(urlsText, "\r", "\n");

			Arraybe<StrA> lines;
			分割文本(urlsText, "\n", lines);

			StrA cleanDir = 路径_保证去尾(m_cfg.defaultDir);
			if (!cleanDir) cleanDir = 取运行目录() + "\\Downloads";

			// 初次提交（dupAction 为空）时先预检是否存在同名任务或磁盘同名文件
			if (!dupAction) {
				int dupCount = 0;
				StrA firstDupName;
				Arraybe<StrA> seenPaths;
				for (int i = 0; i < lines.count; ++i) {
					StrA u = 删首尾空(lines[i]);
					if (!u || !是否合法URL(u)) continue;
					StrA fname = 从URL解析默认文件名(u);
					StrA fpath = cleanDir + "\\" + fname;
					StrA lowPath = 到小写(fpath);
					bool inBatchDup = !数组_加入不重复成员(seenPaths, lowPath);
					if (inBatchDup || _路径是否被其他任务占用(fpath, 0) || UI多协程下载::目标是否存在(fpath)) {
						++dupCount;
						if (!firstDupName) firstDupName = fname;
					}
				}
				if (dupCount > 0) {
					SciterObj res(T_MAP);
					res.置属性("needConfirmDup", true);
					res.置属性("dupFileName", firstDupName);
					res.置属性("dupCount", dupCount);
					return res;
				}
			}

			int added = 0;
			int invalid = 0;
			Arraybe<下载任务*> toStart;
			for (int i = 0; i < lines.count; ++i) {
				StrA u = 删首尾空(lines[i]);
				if (!u) continue;
				if (!是否合法URL(u)) {
					++invalid;
					continue;
				}
				StrA fname = 从URL解析默认文件名(u);
				StrA fpath = cleanDir + "\\" + fname;
				bool isConflict = _路径是否被其他任务占用(fpath, 0) || UI多协程下载::目标是否存在(fpath);

				auto* t = new 下载任务();
				t->id = m_nextId++;
				t->url = u;
				t->saveDir = cleanDir;
				if (isConflict && dupAction == "redownload") {
					_删除同名任务与文件(fpath, t->id);
					t->fileName = fname;
					t->dupResolved = true;
				} else if (isConflict && dupAction == "rename") {
					t->fileName = _确保不重名文件名(cleanDir, fname, t->id);
					t->dupResolved = true;
				} else {
					t->fileName = fname;
				}
				t->category = 任务分类::正在下载;
				t->prevCategory = 任务分类::正在下载;
				t->state = 任务状态::已暂停; // 手动下载直接保持暂停态
				t->createTime = 取现行时间().取时间戳();
				t->workerCount = m_cfg.workerCount;
				_添加任务到列表(t);
				++added;
				if (startNow) {
					toStart.push(t);
				}
			}

			for (int i = 0; i < toStart.count; ++i) {
				_请求开始任务(toStart[i]);
			}

			if (added > 0) {
				_保存任务列表();
				_立即刷新界面(dupAction == "redownload" ? 刷新_全部 : 刷新_下载中);
			}

			SciterObj res(T_MAP);
			res.置属性("added", added);
			res.置属性("invalid", invalid);
			return res;
		});

		dom.注入JS函数("nativeResolveAsyncDup", [this](SciterObj& arg) -> SciterObj {
			int64 id = (int64)arg.取属性("id");
			StrA action = (StrU8)arg.取属性("action");
			下载任务* t = _查找任务(id);
			if (!t) return _返回结果(false);

			if (action == "cancel") {
				unsigned catMask = _分类掩码(t->category);
				_彻底删除任务(t, false);
				_保存任务列表();
				_立即刷新界面(catMask);
				return _返回结果(true);
			}

			StrA cleanDir = 路径_保证去尾(t->saveDir ? t->saveDir : m_cfg.defaultDir);
			if (!cleanDir) cleanDir = 取运行目录() + "\\Downloads";
			StrA baseName = t->fileName ? t->fileName : 从URL解析默认文件名(t->url);
			StrA targetPath = cleanDir + "\\" + baseName;

			if (action == "redownload") {
				_删除同名任务与文件(targetPath, t->id);
				t->fileName = baseName;
			} else {
				t->fileName = _确保不重名文件名(cleanDir, baseName, t->id);
			}
			t->downloadedSize = 0;
			t->dupResolved = true;
			_移动任务分类(t, 任务分类::正在下载);
			_请求开始任务(t);
			_保存任务列表();
			_立即刷新界面(action == "redownload" ? 刷新_全部 : 刷新_下载中);
			return _返回结果(true);
		});

		dom.注入JS函数("nativeTaskAction", [this](SciterObj& arg) -> SciterObj {
			StrA cmd = (StrU8)arg.取属性("cmd");
			bool deleteFile = (bool)arg.取属性("deleteFile");
			int catVal = (int)arg.取属性("cat");
			任务分类 cat = (catVal == 1) ? 任务分类::已完成 : ((catVal == 2) ? 任务分类::垃圾箱 : 任务分类::正在下载);

			// 按数组下标直接 O(1) 收集目标任务指针（免疫后续批量删除/迁移导致的下标偏移）
			Arraybe<下载任务*> targets;
			SciterObj idxObj = arg.取属性("indices");
			int idxCount = idxObj.取数组成员数();
			if (idxCount > 0) {
				Arraybe<下载任务*>& srcList = _取分类列表(cat);
				for (int i = 0; i < idxCount; ++i) {
					int idx = (int)idxObj.取成员(i);
					if (idx >= 0 && idx < srcList.count) {
						数组_加入不重复成员(targets, srcList[idx]);
					}
				}
			}

			if (cmd == "start") {
				for (int i = 0; i < targets.count; ++i) {
					_请求开始任务(targets[i]);
				}
				_保存任务列表();
				_立即刷新界面(刷新_下载中);
				return _返回结果(true);
			}
			if (cmd == "redownload") {
				for (int i = 0; i < targets.count; ++i) {
					下载任务* t = targets[i];
					t->runGen++;
					_清理任务下载句柄(t, true);
					_移动任务分类(t, 任务分类::正在下载);
					t->prevCategory = 任务分类::正在下载;
					t->state = 任务状态::已暂停;
					t->downloadedSize = 0;
					t->errorMsg = "";
					t->dupResolved = true;
					_请求开始任务(t);
				}
				_保存任务列表();
				_立即刷新界面(刷新_下载中 | _分类掩码(cat));
				return _返回结果(true);
			}
			if (cmd == "pause") {
				for (int i = 0; i < targets.count; ++i) {
					_暂停任务(targets[i]);
				}
				_保存任务列表();
				_调度队列();
				_立即刷新界面(刷新_下载中);
				return _返回结果(true);
			}
			if (cmd == "startAll") {
				_开始全部任务();
				return _返回结果(true);
			}
			if (cmd == "pauseAll") {
				_暂停全部任务();
				return _返回结果(true);
			}
			if (cmd == "deleteToTrash") {
				for (int i = 0; i < targets.count; ++i) {
					_移入垃圾箱(targets[i]);
				}
				_保存任务列表();
				_调度队列();
				_立即刷新界面(_分类掩码(cat) | 刷新_垃圾箱);
				return _返回结果(true);
			}
			if (cmd == "restore") {
				for (int i = 0; i < targets.count; ++i) {
					_还原任务(targets[i]);
				}
				_保存任务列表();
				_立即刷新界面(刷新_全部);
				return _返回结果(true);
			}
			if (cmd == "deletePerm") {
				for (int i = 0; i < targets.count; ++i) {
					_彻底删除任务(targets[i], deleteFile);
				}
				_保存任务列表();
				_调度队列();
				_立即刷新界面(_分类掩码(cat));
				return _返回结果(true);
			}
			if (cmd == "emptyTrash") {
				for (int i = m_trashList.count - 1; i >= 0; --i) {
					下载任务* t = m_trashList[i];
					t->runGen++;
					_清理任务下载句柄(t, deleteFile);
					delete t;
				}
				m_trashList.clear();
				_保存任务列表();
				_立即刷新界面(刷新_垃圾箱);
				return _返回结果(true);
			}
			if (cmd == "openFile" && targets.count > 0) {
				下载任务* t = targets[0];
				StrA fullPath = t ? t->取完整路径() : StrA("");
				if (fullPath && 文件是否存在(fullPath)) {
					运行(fullPath);
					return _返回结果(true);
				}
				return _返回结果(false, "本地文件不存在");
			}
			if (cmd == "openFolder" && targets.count > 0) {
				下载任务* t = targets[0];
				if (t) {
					StrA diskPath = t->取磁盘路径();
					if (diskPath && 文件是否存在(diskPath)) {
						运行("explorer.exe", "/select,\"" + diskPath + "\"");
						return _返回结果(true);
					}
					StrA dir = t->saveDir ? t->saveDir : m_cfg.defaultDir;
					if (目录是否存在(dir)) {
						运行("explorer.exe", "\"" + dir + "\"");
						return _返回结果(true);
					}
				}
				return _返回结果(false, "目录不存在");
			}
			if (cmd == "moveTo" && targets.count > 0) {
				下载任务* t = targets[0];
				if (!t) return _返回结果(false, "任务不存在");
				if (t->state == 任务状态::正在连接 || t->state == 任务状态::正在下载) {
					return _返回结果(false, "请先暂停下载后再移动文件");
				}
				StrA initDir = t->saveDir ? t->saveDir : m_cfg.defaultDir;
				StrX chosen = 浏览文件夹Ex(L"选择移动到的目标文件夹", U8toW(initDir), 窗口句柄);
				if (!chosen) return _返回结果(false, "", true);
				StrA newDir = 路径_保证去尾((StrA)chosen);
				创建目录Ex(newDir);
				StrA newPath = newDir + "\\" + (t->fileName ? t->fileName : StrA("download.bin"));
				StrA oldDiskPath = t->取磁盘路径();
				StrA newDiskPath = UI多协程下载::取磁盘路径(newPath, t->state == 任务状态::已完成);
				if (oldDiskPath && 文件是否存在(oldDiskPath) && 到小写(oldDiskPath) != 到小写(newDiskPath)) {
					if (!移动文件(oldDiskPath, newDiskPath, true)) {
						return _返回结果(false, "移动文件失败，可能文件正被占用");
					}
				}
				t->saveDir = newDir;
				// 清掉旧句柄以便下次继续时使用最新路径
				_清理任务下载句柄(t, false);
				_保存任务列表();
				_立即刷新界面(_分类掩码(t->category));
				return _返回结果(true);
			}
			if (cmd == "copyUrl" && targets.count > 0) {
				StrA text;
				for (int i = 0; i < targets.count; ++i) {
					if (text) text += "\r\n";
					text += targets[i]->url;
				}
				if (text) 置剪辑板文本(text);
				return _返回结果(true);
			}
			return _返回结果(false);
		});

		dom.注入JS函数("nativeOpenSettings", [this](SciterObj&) -> SciterObj {
			设置窗口.载入(this, true);
			return true;
		});

		dom.注入JS函数("nativeOpenAbout", [this](SciterObj&) -> SciterObj {
			关于窗口.载入(this, true);
			return true;
		});

		dom.注入JS函数("nativeQuit", [this](SciterObj&) -> SciterObj {
			_执行安全退出();
			return true;
		});

		dom.注入JS函数("nativeSetSort", [this](SciterObj& arg) -> SciterObj {
			int catVal = (int)arg.取属性("cat");
			if (catVal < 0 || catVal > 2) catVal = 0;
			int field = (int)arg.取属性("field");
			bool asc = (bool)arg.取属性("asc");
			if (field >= (int)排序字段::默认 && field <= (int)排序字段::按进度) {
				m_cfg.sortField[catVal] = (排序字段)field;
			}
			m_cfg.sortAsc[catVal] = asc;
			_保存设置();
			_立即刷新界面(刷新_配置 | _分类掩码((任务分类)catVal));
			return true;
		});

		dom.注入JS函数("nativeSetMaxConcurrent", [this](SciterObj& arg) -> SciterObj {
			int mc = (int)arg;
			if (mc < 0) mc = 0;
			if (mc > 10) mc = 10;
			m_cfg.maxConcurrent = (并发模式)mc;
			_保存设置();
			_调度队列();
			_立即刷新界面(刷新_配置 | 刷新_下载中);
			return true;
		});

		dom.注入JS函数("nativeSetAfterDone", [this](SciterObj& arg) -> SciterObj {
			m_scheduler.置完成后动作((int)arg);
			_立即刷新界面(刷新_配置);
			return true;
		});

		dom.注入JS函数("nativeAddSchedule", [this](SciterObj& arg) -> SciterObj {
			if (!m_scheduler.添加((int64)arg.取属性("seconds"), (int)arg.取属性("action"))) {
				return false;
			}
			_立即刷新界面(刷新_配置);
			return true;
		});

		dom.注入JS函数("nativeRemoveSchedule", [this](SciterObj& arg) -> SciterObj {
			m_scheduler.删除((int64)arg);
			_立即刷新界面(刷新_配置);
			return true;
		});
	}

	void 事件_创建本体()
	{
		_加载设置();
		_加载任务列表();
		m_scheduler.置回调(
			[this]() { _开始全部任务(); },
			[this]() { _暂停全部任务(); },
			[this]() { _执行安全退出(); },
			[this]() { _立即刷新界面(刷新_配置); });

		窗口::参数 menuCs;
		menuCs.宽度 = 164;
		menuCs.高度 = 168;
		menuCs.总在最前 = true;
		menuCs.可视 = false;
		托盘菜单.创建(menuCs, this);

		托盘菜单.dom.注入JS函数("onTrayMenuCommand", [this](SciterObj& arg) -> SciterObj {
			StrA cmd = (StrU8)arg;
			if (cmd == "show-main") {
				_显示主界面(false);
			} else if (cmd == "new-task") {
				_显示主界面(true);
			} else if (cmd == "start-all") {
				_开始全部任务();
			} else if (cmd == "pause-all") {
				_暂停全部任务();
			} else if (cmd == "quit") {
				_执行安全退出();
			}
			return true;
		});
	}

	void 事件_创建完毕()
	{
		绑定JS桥接();
		置托盘图标(IDI_ICON1, L"多协程下载器");
	}

	void 事件_托盘(int 操作类型)
	{
		if (操作类型 == 1 || 操作类型 == 2) {
			_显示主界面(false);
		} else if (操作类型 == 3) {
			托盘菜单.弹出();
		}
	}

	bool 事件_被关闭()
	{
		if (!m_quitting && m_cfg.closeToTray) {
			可视_(false);
			return false;
		}
		_执行安全退出();
		return true;
	}

	void 事件_被销毁()
	{
		置托盘图标(NULL);
		_停止进度定时器();
		Arraybe<下载任务*>* lists[3] = { &m_downloadingList, &m_completedList, &m_trashList };
		for (int c = 0; c < 3; ++c) {
			Arraybe<下载任务*>& list = *lists[c];
			for (int i = 0; i < list.count; ++i) {
				_清理任务下载句柄(list[i], false);
				delete list[i];
			}
			list.clear();
		}
	}

	LRESULT 挂接消息(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) override
	{
		if (msg == WM_GETMINMAXINFO) {
			auto* mmi = (MINMAXINFO*)lParam;
			mmi->ptMinTrackSize.x = dpi(360);
			mmi->ptMinTrackSize.y = dpi(460);
			return 0;
		}
		return 窗口::挂接消息(hwnd, msg, wParam, lParam);
	}

#pragma region 组件成员
	struct _st : SciterUI {

	} st;
#pragma endregion
	void 载入(窗口* 父窗 = 0, bool 模态 = 0);
	void 完毕(bool 模态 = 0);
} _启动窗口;
