#include "stdafx.h"

StrA 从URL解析默认文件名(c_StrA url)
{
	if (!url) return "download.bin";
	StrA clean = url;
	ssize_t qPos = 寻找文本(clean, "?");
	if (qPos >= 0) clean = 取文本左边(clean, (size_t)qPos);
	ssize_t hPos = 寻找文本(clean, "#");
	if (hPos >= 0) clean = 取文本左边(clean, (size_t)hPos);
	ssize_t slash = 倒找文本(clean, "/");
	StrA name;
	if (slash >= 0) {
		StrA raw = 取文本右边(clean, clean.len() - (size_t)slash - 1);
		if (raw) name = BEdecode::URL(raw);
	}
	name = 删首尾空(name);
	const char* badChars = "<>:\"/\\|?*";
	for (size_t i = 0; badChars[i]; ++i) {
		char ch[2] = { badChars[i], 0 };
		name = 子文本替换(name, ch, "-");
	}
	if (!name) name = "download.bin";
	return name;
}

bool 是否合法URL(c_StrA url)
{
	StrA low = 到小写(删首尾空(url));
	return 文本_对比左边(low, "http://") || 文本_对比左边(low, "https://");
}