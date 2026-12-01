#pragma once
#include <BEMod.h>
#include "../计划任务.hpp"
#include "../程序集1.h"
#include "../resource.h"

enum class 排序字段 : int
{
	默认 = 0,
	按时间 = 1,
	按类型 = 2,
	按文件名 = 3,
	按文件大小 = 4,
	按状态 = 5,
	按进度 = 6
};

enum class 并发模式 : int
{
	不限制 = 0,
	按顺序下载 = 1
};

enum class 任务分类 : int
{
	正在下载 = 0,
	已完成 = 1,
	垃圾箱 = 2
};

enum 界面刷新项 : unsigned
{
	刷新_无     = 0,
	刷新_下载中 = 1u << 0,
	刷新_已完成 = 1u << 1,
	刷新_垃圾箱 = 1u << 2,
	刷新_配置   = 1u << 3, // 设置、完成后动作、计划任务
	刷新_进度   = 1u << 4,
	刷新_全部   = 刷新_下载中 | 刷新_已完成 | 刷新_垃圾箱 | 刷新_配置
};

enum class 任务状态 : int
{
	等待中 = 0,
	正在连接 = 1,
	正在下载 = 2,
	已暂停 = 3,
	下载失败 = 4,
	已完成 = 5
};

struct 下载器设置
{
	StrA     defaultDir;
	int      workerCount = 4;
	并发模式 maxConcurrent = 并发模式::不限制; // 0=不限制, 1=按顺序下载, >1=最大并发数
	int      chunkSizeKB = 512;
	int      maxRetries = 5;
	bool     closeToTray = true;
	排序字段 sortField[3] = { 排序字段::默认, 排序字段::默认, 排序字段::默认 };
	bool     sortAsc[3] = { true, true, true };
};

struct 下载任务
{
	int64          id = 0;
	StrA           url;
	StrA           fileName;
	StrA           saveDir;
	任务分类       category = 任务分类::正在下载;
	任务分类       prevCategory = 任务分类::正在下载; // 删除前的分类，用于还原
	任务状态       state = 任务状态::已暂停;
	int64          totalSize = 0;
	int64          downloadedSize = 0;
	int64          createTime = 0;
	int64          finishTime = 0;
	int64          trashTime = 0;
	int            workerCount = 4;
	StrA           errorMsg;
	uint64         runGen = 0;
	bool           dupResolved = false;
	UI多协程下载*  dl = nullptr;

	StrA 取完整路径() const
	{
		if (!saveDir || !fileName) return "";
		return 路径_保证去尾(saveDir) + "\\" + fileName;
	}

	StrA 取磁盘路径() const
	{
		return UI多协程下载::取磁盘路径(取完整路径(), state == 任务状态::已完成);
	}

	int64 取速度() const
	{
		return (dl && state == 任务状态::正在下载 && dl->取_下载状态() == 0) ? dl->取_下载速度() : 0;
	}

	int 取进度() const
	{
		if (state == 任务状态::已完成) return 100;
		if (dl && state == 任务状态::正在下载) return dl->取_进度();
		if (totalSize <= 0) return 0;
		int pct = (int)(downloadedSize * 100 / totalSize);
		return pct < 0 ? 0 : (pct > 100 ? 100 : pct);
	}
};
