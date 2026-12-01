(function () {
    "use strict";

    var appState = {
        settings: {
            defaultDir: "",
            workerCount: 4,
            maxConcurrent: 0,
            chunkSizeKB: 512,
            maxRetries: 5,
            closeToTray: true,
            sortFields: [0, 0, 0],
            sortAscs: [true, true, true]
        },
        lists: {
            0: [],
            1: [],
            2: []
        },
        totalSpeed: 0,
        afterDoneAction: 0,
        schedules: []
    };

    var activeCategory = 0; // 0=正在下载, 1=已完成, 2=垃圾箱
    var selectedId = 0;
    var selectedIds = {}; // id -> true（支持 Ctrl+A 全选与 Shift/Ctrl 多选）
    var lastSelectedAnchorId = 0;
    var multiSelectMode = false;
    var checkedIds = {}; // id -> true
    var contextTaskCat = 0;
    var contextTaskIdx = -1;
    var pendingDeleteCat = 0;
    var pendingDeleteIndices = [];
    var pendingDeleteEmptyTrash = false;
    var lastRightClick = { x: 0, y: 0 };
    var moreDismissedTime = 0;
    var splitDismissedTime = 0;
    var toastTimer = null;

    // -------------------------------------------------------------------------
    // 工具函数
    // -------------------------------------------------------------------------
    function formatBytes(bytes) {
        if (bytes === null || bytes === undefined || bytes < 0) return "0B";
        if (bytes < 1024) return Math.round(bytes) + "B";
        var kb = bytes / 1024;
        if (kb < 1024) return kb.toFixed(kb >= 100 ? 0 : 1) + "KB";
        var mb = kb / 1024;
        if (mb < 1024) return mb.toFixed(mb >= 100 ? 1 : 2) + "MB";
        var gb = mb / 1024;
        return gb.toFixed(2) + "GB";
    }

    function formatEta(totalSize, downloadedSize, speed, state) {
        if (state !== 2 || speed <= 0 || totalSize <= 0 || totalSize <= downloadedSize) {
            return "--:--:--";
        }
        var sec = Math.ceil((totalSize - downloadedSize) / speed);
        if (sec < 0) sec = 0;
        var h = Math.floor(sec / 3600);
        var m = Math.floor((sec % 3600) / 60);
        var s = sec % 60;
        var hs = h < 10 ? "0" + h : "" + h;
        var ms = m < 10 ? "0" + m : "" + m;
        var ss = s < 10 ? "0" + s : "" + s;
        return hs + ":" + ms + ":" + ss;
    }

    function formatTimestamp(ts) {
        if (!ts || ts <= 0) return "--:--:--";
        var d = new Date(ts * 1000);
        var p = function (n) { return n < 10 ? "0" + n : "" + n; };
        return d.getFullYear() + "-" + p(d.getMonth() + 1) + "-" + p(d.getDate())
            + " " + p(d.getHours()) + ":" + p(d.getMinutes()) + ":" + p(d.getSeconds());
    }

    function formatMiddleColumn(t, cat) {
        if (cat === 1) {
            return formatTimestamp(t.finishTime || t.createTime);
        }
        if (cat === 2) {
            return formatTimestamp(t.trashTime || t.createTime);
        }
        return formatEta(t.totalSize, t.downloadedSize, t.speed, t.state);
    }

    function formatSizeColumn(t) {
        if (t.totalSize > 0) {
            if (t.category === 1 || t.state === 5) {
                return formatBytes(t.totalSize);
            }
            return formatBytes(t.downloadedSize || 0) + "/" + formatBytes(t.totalSize);
        }
        if (t.downloadedSize > 0) {
            if (t.category === 1 || t.state === 5) {
                return formatBytes(t.downloadedSize);
            }
            return formatBytes(t.downloadedSize) + "/未知";
        }
        return "0B/未知";
    }

    function formatStatusColumn(t) {
        if (t.category === 2) return "";
        switch (t.state) {
            case 0: return "等待中";
            case 1: return "正在开始";
            case 2: return formatBytes(t.speed) + "/s";
            case 3: return "已暂停";
            case 4: return t.errorMsg ? t.errorMsg : "下载失败";
            case 5: return "已完成";
            default: return "";
        }
    }

    function getExt(name) {
        if (!name) return "";
        var dot = name.lastIndexOf(".");
        if (dot < 0 || dot === name.length - 1) return "";
        return name.substring(dot + 1).toLowerCase();
    }

    function getFileIconColor(name) {
        var ext = getExt(name);
        if (ext === "exe" || ext === "msi" || ext === "bat") return "#3b82f6";
        if (ext === "zip" || ext === "rar" || ext === "7z" || ext === "tar" || ext === "gz") return "#f59e0b";
        if (ext === "mp4" || ext === "mkv" || ext === "avi" || ext === "mov" || ext === "flv") return "#8b5cf6";
        if (ext === "mp3" || ext === "flac" || ext === "wav" || ext === "aac") return "#ec4899";
        if (ext === "png" || ext === "jpg" || ext === "jpeg" || ext === "gif" || ext === "webp") return "#10b981";
        if (ext === "pdf" || ext === "doc" || ext === "docx" || ext === "txt") return "#ef4444";
        return "#94a3b8";
    }

    function buildFileIconSvg(name) {
        var clr = getFileIconColor(name);
        return '<svg viewBox="0 0 32 32">'
            + '<path d="M6 3h13l7 7v19H6z" fill="#f8fafc" stroke="' + clr + '" stroke-width="1.5" />'
            + '<path d="M19 3v7h7" fill="none" stroke="' + clr + '" stroke-width="1.5" />'
            + '<line x1="10" y1="15" x2="22" y2="15" stroke="' + clr + '" stroke-width="1.5" />'
            + '<line x1="10" y1="19" x2="22" y2="19" stroke="' + clr + '" stroke-width="1.5" />'
            + '<line x1="10" y1="23" x2="17" y2="23" stroke="' + clr + '" stroke-width="1.5" />'
            + '</svg>';
    }

    function escapeHtml(str) {
        if (!str) return "";
        return String(str)
            .replace(/&/g, "&amp;")
            .replace(/</g, "&lt;")
            .replace(/>/g, "&gt;")
            .replace(/"/g, "&quot;");
    }

    function showToast(msg, isError) {
        var el = document.getElementById("toastBanner");
        if (!el) return;
        el.innerText = msg;
        if (isError) el.classList.add("error");
        else el.classList.remove("error");
        el.style.display = "block";
        if (toastTimer) clearTimeout(toastTimer);
        toastTimer = setTimeout(function () {
            el.style.display = "none";
            var _f = el.offsetHeight;
        }, 2200);
    }
    window.showAppToast = showToast;

    function callNativeTaskAction(payload) {
        if (typeof nativeTaskAction !== "function") return null;
        return nativeTaskAction(payload) || null;
    }

    function getCategoryTasks(cat) {
        return appState.lists[cat] || [];
    }

    function getCheckedIndices(cat) {
        var c = (cat === undefined) ? activeCategory : cat;
        var arr = getCategoryTasks(c);
        var indices = [];
        for (var i = 0; i < arr.length; i++) {
            if (checkedIds[arr[i].id]) {
                indices.push(i);
            }
        }
        return indices;
    }

    function getSelectedIndices(cat) {
        var c = (cat === undefined) ? activeCategory : cat;
        var arr = getCategoryTasks(c);
        var indices = [];
        for (var i = 0; i < arr.length; i++) {
            if (selectedIds[arr[i].id]) {
                indices.push(i);
            }
        }
        if (indices.length === 0 && selectedId) {
            for (var j = 0; j < arr.length; j++) {
                if (arr[j].id === selectedId) {
                    indices.push(j);
                    break;
                }
            }
        }
        return indices;
    }

    function getTargetIndicesForBatch(cat) {
        if (multiSelectMode) {
            return getCheckedIndices(cat);
        }
        return getSelectedIndices(cat);
    }

    // -------------------------------------------------------------------------
    // 渲染逻辑
    // -------------------------------------------------------------------------
    function setTextIfChanged(el, text) {
        if (el && el.innerText !== text) el.innerText = text;
    }

    function setDisabledIfChanged(el, disabled) {
        if (!el) return;
        var has = el.hasAttribute("disabled");
        if (disabled && !has) el.setAttribute("disabled", "");
        else if (!disabled && has) el.removeAttribute("disabled");
    }

    function setDisplayIfChanged(el, disp) {
        if (!el || el.style.display === disp) return;
        el.style.display = disp;
        var _f = el.offsetHeight;
    }

    function updateHeaderCounts(cnt0, cnt1, cnt2) {
        setTextIfChanged(document.getElementById("titleDownloading"), cnt0 > 0 ? "正在下载 (" + cnt0 + ")" : "正在下载");
        setTextIfChanged(document.getElementById("titleCompleted"), cnt1 > 0 ? "已完成 (" + cnt1 + ")" : "已完成");
        setTextIfChanged(document.getElementById("titleTrash"), cnt2 > 0 ? "垃圾箱 (" + cnt2 + ")" : "垃圾箱");
    }

    function updateToolbarState() {
        var g0 = document.getElementById("toolsDownloading");
        var g1 = document.getElementById("toolsCompleted");
        var g2 = document.getElementById("toolsTrash");
        setDisplayIfChanged(g0, activeCategory === 0 ? "block" : "none");
        setDisplayIfChanged(g1, activeCategory === 1 ? "block" : "none");
        setDisplayIfChanged(g2, activeCategory === 2 ? "block" : "none");

        var targetIndices = getTargetIndicesForBatch();
        var hasTarget = targetIndices.length > 0;
        var dlCount = (appState.lists[0] || []).length;

        if (activeCategory === 0) {
            var btnStart = document.getElementById("btnStart");
            var btnPause = document.getElementById("btnPause");
            var btnDelDl = document.getElementById("btnDeleteDl");
            setDisabledIfChanged(btnStart, dlCount === 0);
            setDisabledIfChanged(btnPause, dlCount === 0);
            setDisabledIfChanged(btnDelDl, !hasTarget);
        } else if (activeCategory === 1) {
            var btnOpenFile = document.getElementById("btnOpenFile");
            var btnOpenFolder = document.getElementById("btnOpenFolder");
            var btnDelDone = document.getElementById("btnDeleteDone");
            setDisabledIfChanged(btnOpenFile, !hasTarget);
            setDisabledIfChanged(btnOpenFolder, !hasTarget);
            setDisabledIfChanged(btnDelDone, !hasTarget);
        } else {
            var btnRestore = document.getElementById("btnRestore");
            var btnDelPerm = document.getElementById("btnDeletePerm");
            setDisabledIfChanged(btnRestore, !hasTarget);
            setDisabledIfChanged(btnDelPerm, !hasTarget);
        }

        // 多选栏
        var multiBar = document.getElementById("multiBar");
        if (multiSelectMode) {
            if (!document.body.classList.contains("multi-mode")) document.body.classList.add("multi-mode");
            setDisplayIfChanged(multiBar, "block");
            setTextIfChanged(document.getElementById("multiCountText"), "已选择 " + getCheckedIndices().length + " 项");
        } else {
            if (document.body.classList.contains("multi-mode")) document.body.classList.remove("multi-mode");
            setDisplayIfChanged(multiBar, "none");
        }
    }

    function updateStatusBar() {
        setTextIfChanged(document.getElementById("totalSpeedText"), formatBytes(appState.totalSpeed) + "/s");
    }

    function buildPrimaryBtnInfo(cat, state) {
        if (cat === 0) {
            if (state === 0 || state === 1 || state === 2) {
                return {
                    act: "pause",
                    title: "暂停",
                    svg: '<svg viewBox="0 0 12 12"><line x1="4" y1="2.5" x2="4" y2="9.5"/><line x1="8" y1="2.5" x2="8" y2="9.5"/></svg>'
                };
            }
            return {
                act: "start",
                title: "开始下载",
                svg: '<svg viewBox="0 0 12 12"><polygon points="3.5,2 10,6 3.5,10" fill="#5b6573" stroke="none"/></svg>'
            };
        }
        if (cat === 1) {
            return {
                act: "openFolder",
                title: "打开文件夹",
                svg: '<svg viewBox="0 0 12 12"><path d="M1.5 3h3l1 1h5v5.5h-9z"/></svg>'
            };
        }
        return {
            act: "restore",
            title: "还原",
            svg: '<svg viewBox="0 0 12 12"><path d="M4.5 7L2.5 5l2-2"/><path d="M2.5 5h4.5a2.5 2.5 0 1 1 0 5H5"/></svg>'
        };
    }

    function computeRowClass(t) {
        var cls = "task-item";
        if (selectedIds[t.id] || t.id === selectedId) cls += " selected";
        if (checkedIds[t.id]) cls += " checked";
        if (t.state === 2) cls += " state-downloading";
        else if (t.state === 3 || t.state === 0) cls += " state-paused";
        else if (t.state === 4) cls += " state-failed";
        else if (t.state === 5) cls += " state-done";
        return cls;
    }

    function updateTaskRowInPlace(row, t, cat) {
        var cls = computeRowClass(t);
        if (row.className !== cls) row.className = cls;

        var pct = Math.max(0, Math.min(100, t.progress || 0));
        if (t.state === 5) pct = 100;
        var widthStr = pct + "%";

        var nameEl = row.querySelector(".task-name");
        var wantName = t.fileName || "";
        if (nameEl && nameEl.innerText !== wantName) {
            nameEl.innerText = wantName;
            nameEl.setAttribute("title", wantName);
            var iconEl = row.querySelector(".task-icon");
            if (iconEl) iconEl.innerHTML = buildFileIconSvg(wantName);
        }

        var fillEl = row.querySelector(".task-prog-fill");
        if (fillEl && fillEl.getAttribute("data-pct") !== widthStr) {
            fillEl.style.width = widthStr;
            fillEl.setAttribute("data-pct", widthStr);
        }

        var sizeEl = row.querySelector(".meta-size");
        var wantSize = formatSizeColumn(t);
        if (sizeEl && sizeEl.innerText !== wantSize) sizeEl.innerText = wantSize;

        var etaEl = row.querySelector(".meta-eta");
        var wantEta = formatMiddleColumn(t, cat);
        if (etaEl && etaEl.innerText !== wantEta) etaEl.innerText = wantEta;

        var statusEl = row.querySelector(".meta-status");
        var wantStatus = formatStatusColumn(t);
        if (statusEl && statusEl.innerText !== wantStatus) statusEl.innerText = wantStatus;

        var toggleBtn = row.querySelector(".row-toggle");
        var pInfo = buildPrimaryBtnInfo(cat, t.state);
        if (toggleBtn && toggleBtn.getAttribute("data-act") !== pInfo.act) {
            toggleBtn.setAttribute("data-act", pInfo.act);
            toggleBtn.setAttribute("title", pInfo.title);
            toggleBtn.innerHTML = pInfo.svg;
        }
    }

    function createTaskRowHtml(t, cat, idx) {
        var cls = computeRowClass(t);
        var pct = Math.max(0, Math.min(100, t.progress || 0));
        if (t.state === 5) pct = 100;

        var pBtn = buildPrimaryBtnInfo(cat, t.state);
        var primaryBtnHtml = '<button class="row-btn row-toggle" data-act="' + pBtn.act + '" title="' + pBtn.title + '">'
            + pBtn.svg
            + '</button>';

        var delTitle = cat === 2 ? "彻底删除" : "删除到垃圾箱";
        var delAct = cat === 2 ? "deletePermOne" : "deleteToTrash";
        var delBtnHtml = '<button class="row-btn row-del" data-act="' + delAct + '" title="' + delTitle + '">'
            + '<svg viewBox="0 0 12 12"><line x1="2.5" y1="2.5" x2="9.5" y2="9.5"/><line x1="9.5" y1="2.5" x2="2.5" y2="9.5"/></svg>'
            + '</button>';

        return '<div class="' + cls + '" data-idx="' + idx + '" data-id="' + t.id + '">'
            + '<span class="row-check"><span class="row-check-mark"></span></span>'
            + '<div class="task-icon">' + buildFileIconSvg(t.fileName) + '</div>'
            + '<div class="task-mid">'
            +   '<div class="task-top">'
            +     '<div class="task-info">'
            +       '<div class="task-name" title="' + escapeHtml(t.fileName) + '">' + escapeHtml(t.fileName) + '</div>'
            +       '<div class="task-prog-track"><div class="task-prog-fill" data-pct="' + pct + '%" style="width:' + pct + '%;"></div><div class="task-prog-rest"></div></div>'
            +     '</div>'
            +     '<div class="task-actions">' + primaryBtnHtml + delBtnHtml + '</div>'
            +   '</div>'
            +   '<div class="task-meta">'
            +     '<span class="meta-size">' + escapeHtml(formatSizeColumn(t)) + '</span>'
            +     '<span class="meta-eta">' + escapeHtml(formatMiddleColumn(t, cat)) + '</span>'
            +     '<span class="meta-status">' + escapeHtml(formatStatusColumn(t)) + '</span>'
            +   '</div>'
            + '</div>'
            + '</div>';
    }

    function renderCategoryList(cat, containerId, emptyText) {
        var container = document.getElementById(containerId);
        var tasks = getCategoryTasks(cat);
        if (tasks.length === 0) {
            if (!container.querySelector(".empty-state")) {
                container.innerHTML = '<div class="empty-state"><span>' + emptyText + '</span></div>';
            }
            return 0;
        }

        var emptyEl = container.querySelector(".empty-state");
        if (emptyEl) emptyEl.remove();

        var existingRows = container.querySelectorAll(".task-item");
        if (existingRows.length === 0) {
            var initHtml = "";
            for (var m = 0; m < tasks.length; m++) {
                initHtml += createTaskRowHtml(tasks[m], cat, m);
            }
            container.innerHTML = initHtml;
            return tasks.length;
        }

        // 复用已有 DOM 节点并保持 container.children[i] 与 appState.lists[cat][i] 严格 1:1 对齐
        var existingById = {};
        var wantedIds = {};
        for (var r = 0; r < existingRows.length; r++) {
            var rid = parseInt(existingRows[r].getAttribute("data-id"), 10);
            existingById[rid] = existingRows[r];
        }
        for (var w = 0; w < tasks.length; w++) {
            wantedIds[tasks[w].id] = true;
        }
        for (var d = 0; d < existingRows.length; d++) {
            var did = parseInt(existingRows[d].getAttribute("data-id"), 10);
            if (!wantedIds[did]) {
                existingRows[d].remove();
            }
        }

        for (var i = 0; i < tasks.length; i++) {
            var t = tasks[i];
            var row = existingById[t.id];
            if (row) {
                updateTaskRowInPlace(row, t, cat);
                var idxStr = String(i);
                if (row.getAttribute("data-idx") !== idxStr) {
                    row.setAttribute("data-idx", idxStr);
                }
            } else {
                var tmp = document.createElement("div");
                tmp.innerHTML = createTaskRowHtml(t, cat, i);
                row = tmp.firstElementChild;
            }
            var curChild = container.children[i];
            if (curChild !== row) {
                container.insertBefore(row, curChild || null);
            }
        }
        return tasks.length;
    }

    var CATEGORY_META = [
        { containerId: "listDownloading", emptyText: "没有正在下载的任务" },
        { containerId: "listCompleted", emptyText: "没有已完成任务" },
        { containerId: "listTrash", emptyText: "垃圾箱为空" }
    ];

    function renderAll() {
        var c0 = renderCategoryList(0, CATEGORY_META[0].containerId, CATEGORY_META[0].emptyText);
        var c1 = renderCategoryList(1, CATEGORY_META[1].containerId, CATEGORY_META[1].emptyText);
        var c2 = renderCategoryList(2, CATEGORY_META[2].containerId, CATEGORY_META[2].emptyText);
        updateHeaderCounts(c0, c1, c2);
        updateToolbarState();
        updateStatusBar();
    }

    function switchCategory(cat) {
        if (activeCategory === cat) return;
        activeCategory = cat;
        var headers = [
            document.getElementById("hdrDownloading"),
            document.getElementById("hdrCompleted"),
            document.getElementById("hdrTrash")
        ];
        var lists = [
            document.getElementById("listDownloading"),
            document.getElementById("listCompleted"),
            document.getElementById("listTrash")
        ];
        for (var i = 0; i < 3; i++) {
            if (i === cat) {
                headers[i].classList.add("active");
                lists[i].classList.remove("collapsed");
            } else {
                headers[i].classList.remove("active");
                lists[i].classList.add("collapsed");
            }
        }
        updateToolbarState();
    }

    // -------------------------------------------------------------------------
    // C++ 同步回调（低频分类增量 + 高频下标直达进度）
    // -------------------------------------------------------------------------
    window.onAppStateSync = function (data) {
        if (!data) return;
        try {
            if (data.settings) {
                appState.settings = data.settings;
            }
            if (data.totalSpeed !== undefined) {
                appState.totalSpeed = data.totalSpeed || 0;
            }
            if (data.afterDoneAction !== undefined) {
                appState.afterDoneAction = data.afterDoneAction || 0;
            }
            if (data.schedules !== undefined) {
                appState.schedules = data.schedules || [];
            }

            if (data.lists) {
                for (var c = 0; c < 3; c++) {
                    var key = String(c);
                    if (Object.prototype.hasOwnProperty.call(data.lists, key)) {
                        appState.lists[c] = data.lists[key] || [];
                        renderCategoryList(c, CATEGORY_META[c].containerId, CATEGORY_META[c].emptyText);
                    }
                }
            }

            updateHeaderCounts(
                (appState.lists[0] || []).length,
                (appState.lists[1] || []).length,
                (appState.lists[2] || []).length
            );
            updateToolbarState();
            updateStatusBar();
            updateClockBtnBadge();
            refreshAfterDoneSubMenu();
            if (document.getElementById("modalSchedule").classList.contains("active")) {
                renderScheduleList();
            }
        } catch (e) {
        }
    };

    window.onDownloadProgressSync = function (data) {
        if (!data) return;
        try {
            if (data.totalSpeed !== undefined) {
                appState.totalSpeed = data.totalSpeed || 0;
                updateStatusBar();
            }
            var items = data.items;
            if (!items || items.length === 0) return;

            var dlList = appState.lists[0] || [];
            var dlContainer = document.getElementById("listDownloading");
            for (var i = 0; i < items.length; i++) {
                var it = items[i];
                var t = dlList[it.idx];
                if (!t || t.id !== it.id) continue;
                t.state = it.state;
                t.progress = it.progress;
                if (it.totalSize !== undefined) t.totalSize = it.totalSize;
                t.downloadedSize = it.downloadedSize;
                t.speed = it.speed;
                if (it.fileName) t.fileName = it.fileName;

                var row = dlContainer ? dlContainer.children[it.idx] : null;
                if (row) {
                    updateTaskRowInPlace(row, t, 0);
                }
            }
        } catch (e) {
        }
    };

    window.openNewTaskModal = function () {
        var overlay = document.getElementById("modalNewTask");
        var tip = document.getElementById("newTaskTip");
        var input = document.getElementById("newTaskInput");
        tip.style.display = "none";
        input.value = "";
        syncNewTaskPlaceholder();
        overlay.classList.add("active");
        setTimeout(function () { input.focus(); }, 20);
    };

    function closeModalOverlay(overlay) {
        overlay.classList.remove("active");
        var _f = overlay.offsetHeight;
    }

    function openSettingsModal() {
        if (typeof nativeOpenSettings === "function") {
            nativeOpenSettings();
        }
    }

    function openConfirmDeleteModal(cat, indices, isEmptyTrash) {
        pendingDeleteCat = cat;
        pendingDeleteIndices = indices || [];
        pendingDeleteEmptyTrash = !!isEmptyTrash;
        var msgEl = document.getElementById("confirmDeleteMsg");
        if (pendingDeleteEmptyTrash) {
            msgEl.innerText = "确定要彻底清空垃圾箱中的所有任务吗？";
        } else {
            msgEl.innerText = "确定要彻底删除所选的 " + pendingDeleteIndices.length + " 个任务吗？";
        }
        document.getElementById("chkDeleteLocalFile").checked = false;
        document.getElementById("modalConfirmDelete").classList.add("active");
    }

    // -------------------------------------------------------------------------
    // 手风琴与列表事件
    // -------------------------------------------------------------------------
    document.querySelectorAll(".cat-header").forEach(function (hdr) {
        hdr.addEventListener("click", function () {
            var cat = parseInt(hdr.getAttribute("data-cat"), 10);
            switchCategory(cat);
        });
    });

    function bindListEvents(listEl, cat) {
        listEl.addEventListener("mousedown", function (evt) {
            if (evt.shiftKey || evt.ctrlKey) {
                evt.preventDefault();
            }
            var row = evt.target.closest(".task-item");
            if (!row) return;
            var idx = parseInt(row.getAttribute("data-idx"), 10);
            var t = getCategoryTasks(cat)[idx];
            if (!t) return;
            var id = t.id;
            if (evt.button === 2) {
                if (!selectedIds[id]) {
                    selectedIds = {};
                    selectedIds[id] = true;
                    lastSelectedAnchorId = id;
                }
                selectedId = id;
                lastRightClick.x = evt.windowX !== undefined ? evt.windowX : evt.clientX;
                lastRightClick.y = evt.windowY !== undefined ? evt.windowY : evt.clientY;
                renderAll();
            }
        });

        listEl.addEventListener("click", function (evt) {
            var row = evt.target.closest(".task-item");
            if (!row) return;
            var idx = parseInt(row.getAttribute("data-idx"), 10);
            var list = getCategoryTasks(cat);
            var t = list[idx];
            if (!t) return;
            var id = t.id;

            var btn = evt.target.closest(".row-btn");
            if (btn) {
                evt.stopPropagation();
                selectedId = id;
                if (!selectedIds[id]) {
                    selectedIds = {};
                    selectedIds[id] = true;
                    lastSelectedAnchorId = id;
                }
                var act = btn.getAttribute("data-act");
                if (act === "deletePermOne") {
                    openConfirmDeleteModal(cat, [idx], false);
                } else {
                    var res = callNativeTaskAction({ cmd: act, cat: cat, indices: [idx] });
                    if (res && res.ok === false && res.msg) showToast(res.msg, true);
                }
                return;
            }

            if (evt.shiftKey) {
                var anchor = lastSelectedAnchorId || selectedId || id;
                var idxA = -1, idxB = idx;
                for (var i = 0; i < list.length; i++) {
                    if (list[i].id === anchor) { idxA = i; break; }
                }
                if (idxA < 0) idxA = idxB;
                if (idxA >= 0 && idxB >= 0) {
                    var start = Math.min(idxA, idxB);
                    var end = Math.max(idxA, idxB);
                    if (!evt.ctrlKey) selectedIds = {};
                    for (var k = start; k <= end; k++) {
                        selectedIds[list[k].id] = true;
                        if (multiSelectMode) checkedIds[list[k].id] = true;
                    }
                } else {
                    selectedIds = {};
                    selectedIds[id] = true;
                }
                if (!lastSelectedAnchorId) lastSelectedAnchorId = anchor;
                selectedId = id;
            } else if (evt.ctrlKey) {
                if (!selectedIds[selectedId] && selectedId && selectedId !== id) {
                    selectedIds[selectedId] = true;
                }
                if (selectedIds[id]) {
                    delete selectedIds[id];
                } else {
                    selectedIds[id] = true;
                }
                selectedId = id;
                lastSelectedAnchorId = id;
                if (multiSelectMode) {
                    if (checkedIds[id]) delete checkedIds[id];
                    else checkedIds[id] = true;
                }
            } else {
                selectedIds = {};
                selectedIds[id] = true;
                selectedId = id;
                lastSelectedAnchorId = id;
                if (multiSelectMode) {
                    if (checkedIds[id]) delete checkedIds[id];
                    else checkedIds[id] = true;
                }
            }
            renderAll();
        });

        listEl.addEventListener("dblclick", function (evt) {
            var row = evt.target.closest(".task-item");
            if (!row) return;
            var idx = parseInt(row.getAttribute("data-idx"), 10);
            var t = getCategoryTasks(cat)[idx];
            if (!t) return;
            if (cat === 1) {
                var res = callNativeTaskAction({ cmd: "openFile", cat: cat, indices: [idx] });
                if (res && res.ok === false && res.msg) showToast(res.msg, true);
            } else if (cat === 0) {
                if (t.state === 0 || t.state === 1 || t.state === 2) {
                    callNativeTaskAction({ cmd: "pause", cat: cat, indices: [idx] });
                } else {
                    callNativeTaskAction({ cmd: "start", cat: cat, indices: [idx] });
                }
            }
        });

        listEl.addEventListener("contextmenu", function (evt) {
            var row = evt.target.closest(".task-item");
            if (!row) return;
            evt.preventDefault();
            evt.stopPropagation();
            var idx = parseInt(row.getAttribute("data-idx"), 10);
            showTaskContextMenu(cat, idx, evt);
        });
    }

    bindListEvents(document.getElementById("listDownloading"), 0);
    bindListEvents(document.getElementById("listCompleted"), 1);
    bindListEvents(document.getElementById("listTrash"), 2);

    // -------------------------------------------------------------------------
    // 任务右键菜单
    // -------------------------------------------------------------------------
    function showTaskContextMenu(cat, idx, evt) {
        var t = getCategoryTasks(cat)[idx];
        if (!t) return;
        contextTaskCat = cat;
        contextTaskIdx = idx;
        var menu = document.getElementById("taskContextMenu");
        var html = "";

        if (cat === 2) {
            html += '<div class="pop-item" data-ctx="restore"><span class="pop-label">还原任务(R)</span></div>';
            html += '<div class="pop-item" data-ctx="deletePerm"><span class="pop-label">彻底删除(Q)</span></div>';
            html += '<div class="pop-sep"></div>';
            html += '<div class="pop-item" data-ctx="copyUrl"><span class="pop-label">复制下载链接(C)</span></div>';
        } else {
            html += '<div class="pop-item" data-ctx="openFolder"><span class="pop-label">打开文件夹(F)</span></div>';
            if (cat === 0) {
                if (t.state === 0 || t.state === 1 || t.state === 2) {
                    html += '<div class="pop-item" data-ctx="pause"><span class="pop-label">暂停(P)</span></div>';
                } else {
                    html += '<div class="pop-item" data-ctx="start"><span class="pop-label">开始(S)</span></div>';
                }
            } else {
                html += '<div class="pop-item" data-ctx="openFile"><span class="pop-label">打开文件(O)</span></div>';
                html += '<div class="pop-item" data-ctx="redownload"><span class="pop-label">重新下载(R)</span></div>';
            }
            html += '<div class="pop-item" data-ctx="deleteToTrash"><span class="pop-label">删除(D)</span></div>';
            html += '<div class="pop-item" data-ctx="deletePerm"><span class="pop-label">彻底删除(Q)</span></div>';
            html += '<div class="pop-item" data-ctx="moveTo"><span class="pop-label">移动文件到...</span></div>';
            html += '<div class="pop-sep"></div>';
            html += '<div class="pop-item" data-ctx="copyUrl"><span class="pop-label">复制下载链接(C)</span></div>';
        }
        menu.innerHTML = html;

        var x = evt.windowX || lastRightClick.x || evt.clientX || 0;
        var y = evt.windowY || lastRightClick.y || evt.clientY || 0;
        document.body.popup(menu, { anchorAt: 7, popupAt: 7, x: x, y: y });
    }

    document.getElementById("taskContextMenu").addEventListener("mouseup", function (evt) {
        if (evt.button !== 1 && evt.button !== 0) return;
        var item = evt.target.closest(".pop-item");
        if (!item || item.hasAttribute("disabled")) return;
        evt.preventDefault();
        evt.stopPropagation();
        var act = item.getAttribute("data-ctx");
        document.getElementById("taskContextMenu").state.popup = false;

        if (contextTaskIdx < 0) return;
        var ctxTask = getCategoryTasks(contextTaskCat)[contextTaskIdx];
        if (!ctxTask) return;

        var batchIndices = [contextTaskIdx];
        if (multiSelectMode && checkedIds[ctxTask.id]) {
            var cList = getCheckedIndices(contextTaskCat);
            if (cList.length > 0) batchIndices = cList;
        } else if (selectedIds[ctxTask.id]) {
            var sList = getSelectedIndices(contextTaskCat);
            if (sList.length > 0) batchIndices = sList;
        }
        if (act === "deletePerm") {
            openConfirmDeleteModal(contextTaskCat, batchIndices, false);
            return;
        }
        var targetIndices = (act === "openFile" || act === "openFolder" || act === "moveTo") ? [contextTaskIdx] : batchIndices;
        var res = callNativeTaskAction({ cmd: act, cat: contextTaskCat, indices: targetIndices });
        if (act === "deleteToTrash" || act === "restore" || act === "redownload") {
            selectedIds = {};
            selectedId = 0;
            checkedIds = {};
        }
        if (act === "redownload") {
            switchCategory(0);
        } else if (act === "copyUrl") {
            showToast("已复制下载链接到剪辑板");
        } else if (res && res.ok === false && res.msg) {
            showToast(res.msg, true);
        }
    });

    // Ctrl+A 全选当前分类任务
    document.addEventListener("keydown", function (evt) {
        var isCtrlA = (evt.ctrlKey || evt.metaKey) && (evt.key === "a" || evt.key === "A" || evt.keyCode === 65);
        if (!isCtrlA) return;
        var tag = evt.target && evt.target.tagName ? evt.target.tagName.toLowerCase() : "";
        if (tag === "input" || tag === "textarea") return;
        if (document.querySelector(".modal-overlay.active")) return;

        var list = getCategoryTasks(activeCategory);
        if (list.length > 0) {
            selectedIds = {};
            for (var i = 0; i < list.length; i++) {
                selectedIds[list[i].id] = true;
                if (multiSelectMode) checkedIds[list[i].id] = true;
            }
            if (!selectedId || !selectedIds[selectedId]) {
                selectedId = list[0].id;
                lastSelectedAnchorId = list[0].id;
            }
            renderAll();
        }
        evt.preventDefault();
        evt.stopPropagation();
    });

    // -------------------------------------------------------------------------
    // 工具栏按钮事件
    // -------------------------------------------------------------------------
    document.getElementById("btnNewTask").addEventListener("click", function () {
        openNewTaskModal();
    });

    document.getElementById("btnStart").addEventListener("click", function () {
        if (this.hasAttribute("disabled")) return;
        var indices = getTargetIndicesForBatch(0);
        if (indices.length > 0) callNativeTaskAction({ cmd: "start", cat: 0, indices: indices });
        else callNativeTaskAction({ cmd: "startAll", cat: 0, indices: [] });
    });

    document.getElementById("btnPause").addEventListener("click", function () {
        if (this.hasAttribute("disabled")) return;
        var indices = getTargetIndicesForBatch(0);
        if (indices.length > 0) callNativeTaskAction({ cmd: "pause", cat: 0, indices: indices });
        else callNativeTaskAction({ cmd: "pauseAll", cat: 0, indices: [] });
    });

    document.getElementById("btnDeleteDl").addEventListener("click", function () {
        if (this.hasAttribute("disabled")) return;
        var indices = getTargetIndicesForBatch(0);
        if (indices.length > 0) {
            callNativeTaskAction({ cmd: "deleteToTrash", cat: 0, indices: indices });
            checkedIds = {};
            selectedIds = {};
            selectedId = 0;
        }
    });

    document.getElementById("btnOpenFile").addEventListener("click", function () {
        if (this.hasAttribute("disabled")) return;
        var indices = getTargetIndicesForBatch(1);
        if (indices.length > 0) {
            var res = callNativeTaskAction({ cmd: "openFile", cat: 1, indices: [indices[0]] });
            if (res && res.ok === false && res.msg) showToast(res.msg, true);
        }
    });

    document.getElementById("btnOpenFolder").addEventListener("click", function () {
        if (this.hasAttribute("disabled")) return;
        var indices = getTargetIndicesForBatch(1);
        if (indices.length > 0) {
            var res = callNativeTaskAction({ cmd: "openFolder", cat: 1, indices: [indices[0]] });
            if (res && res.ok === false && res.msg) showToast(res.msg, true);
        }
    });

    document.getElementById("btnDeleteDone").addEventListener("click", function () {
        if (this.hasAttribute("disabled")) return;
        var indices = getTargetIndicesForBatch(1);
        if (indices.length > 0) {
            callNativeTaskAction({ cmd: "deleteToTrash", cat: 1, indices: indices });
            checkedIds = {};
            selectedIds = {};
            selectedId = 0;
        }
    });

    document.getElementById("btnRestore").addEventListener("click", function () {
        if (this.hasAttribute("disabled")) return;
        var indices = getTargetIndicesForBatch(2);
        if (indices.length > 0) {
            callNativeTaskAction({ cmd: "restore", cat: 2, indices: indices });
            checkedIds = {};
            selectedIds = {};
            selectedId = 0;
        }
    });

    document.getElementById("btnDeletePerm").addEventListener("click", function () {
        if (this.hasAttribute("disabled")) return;
        var indices = getTargetIndicesForBatch(2);
        if (indices.length > 0) {
            openConfirmDeleteModal(2, indices, false);
        }
    });

    // 多选操作条
    document.getElementById("btnSelectAll").addEventListener("click", function () {
        var list = getCategoryTasks(activeCategory);
        for (var i = 0; i < list.length; i++) checkedIds[list[i].id] = true;
        renderAll();
    });

    document.getElementById("btnClearSel").addEventListener("click", function () {
        checkedIds = {};
        renderAll();
    });

    document.getElementById("btnExitMulti").addEventListener("click", function () {
        multiSelectMode = false;
        checkedIds = {};
        renderAll();
    });

    // -------------------------------------------------------------------------
    // 底部时钟菜单与计划任务模态窗
    // -------------------------------------------------------------------------
    var btnStatusClock = document.getElementById("btnStatusSettings");
    var clockMenuPopup = document.getElementById("clockMenuPopup");
    var afterDoneSubPopup = document.getElementById("afterDoneSubPopup");
    var modalSchedule = document.getElementById("modalSchedule");
    var schedTip = document.getElementById("schedTip");
    var clockDismissedTime = 0;

    function updateClockBtnBadge() {
        var active = (appState.afterDoneAction > 0) || (appState.schedules && appState.schedules.length > 0);
        if (active) btnStatusClock.classList.add("has-active");
        else btnStatusClock.classList.remove("has-active");
    }

    function refreshAfterDoneSubMenu() {
        var cur = Number(appState.afterDoneAction) || 0;
        afterDoneSubPopup.querySelectorAll(".pop-item[data-after]").forEach(function (el) {
            var val = parseInt(el.getAttribute("data-after"), 10);
            var chk = el.querySelector(".pop-check");
            chk.innerText = (val === cur) ? "✓" : "";
        });
    }

    btnStatusClock.addEventListener("mousedown", function (evt) {
        if (evt.target && evt.target.closest("menu, popup")) return;
        if (evt.button !== 1 && evt.button !== 0) return;
        evt.preventDefault();
        if (clockMenuPopup.state.popup) {
            clockMenuPopup.state.popup = false;
            return;
        }
        if (Date.now() - clockDismissedTime < 150) return;
        refreshAfterDoneSubMenu();
        resetPopupItemsState(clockMenuPopup);
        btnStatusClock.getBoundingClientRect();
        btnStatusClock.popup(clockMenuPopup, { anchorAt: 7, popupAt: 1 });
    });

    clockMenuPopup.addEventListener("popupdismissed", function () {
        clockDismissedTime = Date.now();
    });

    clockMenuPopup.addEventListener("mousedown", function (evt) {
        evt.stopPropagation();
    });

    document.getElementById("miAfterDoneEntry").addEventListener("mouseenter", function () {
        refreshAfterDoneSubMenu();
    });

    var schedActionNames = ["开始全部任务", "暂停全部任务", "关机", "睡眠", "退出程序"];
    var afterDoneNames = ["", "关机", "睡眠", "退出"];

    function formatRemain(sec) {
        sec = Math.max(0, Math.floor(sec));
        var h = Math.floor(sec / 3600);
        var m = Math.floor((sec % 3600) / 60);
        var s = sec % 60;
        return (h > 0 ? (h + "时") : "") + (m > 0 || h > 0 ? (m + "分") : "") + s + "秒";
    }

    function renderScheduleList() {
        var box = document.getElementById("schedList");
        var list = appState.schedules || [];
        if (list.length === 0) {
            if (!box.querySelector(".sched-empty")) {
                box.innerHTML = '<div class="sched-empty">暂无计划任务</div>';
            }
            return;
        }
        var existingRows = box.querySelectorAll(".sched-row");
        var sameShape = existingRows.length === list.length;
        if (sameShape) {
            for (var i = 0; i < list.length; i++) {
                if (parseInt(existingRows[i].getAttribute("data-sid"), 10) !== list[i].id) {
                    sameShape = false;
                    break;
                }
            }
        }
        if (sameShape) {
            for (var i = 0; i < list.length; i++) {
                var it = list[i];
                var actName = schedActionNames[it.action] || "执行任务";
                var text = formatRemain(it.remainSec) + " 后 · " + actName;
                var txtEl = existingRows[i].querySelector(".sched-row-text");
                if (txtEl && txtEl.innerText !== text) {
                    txtEl.innerText = text;
                }
            }
            return;
        }
        var html = "";
        for (var i = 0; i < list.length; i++) {
            var it = list[i];
            var actName = schedActionNames[it.action] || "执行任务";
            html += '<div class="sched-row" data-sid="' + it.id + '">';
            html += '<span class="sched-row-text">' + formatRemain(it.remainSec) + ' 后 · ' + actName + '</span>';
            html += '<button class="sched-row-del" data-sid="' + it.id + '">取消</button>';
            html += '</div>';
        }
        box.innerHTML = html;
    }

    var schedActionVal = 0;
    var schedActionSelect = document.getElementById("schedActionSelect");
    var schedActionCaption = document.getElementById("schedActionCaption");
    var schedActionPopup = document.getElementById("schedActionPopup");
    var schedSelectDismissedTime = 0;

    function syncSchedActionSelect() {
        schedActionCaption.innerText = schedActionNames[schedActionVal] || "开始全部任务";
        schedActionPopup.querySelectorAll(".option-item").forEach(function (el) {
            var v = parseInt(el.getAttribute("data-val"), 10);
            if (v === schedActionVal) el.classList.add("hot");
            else el.classList.remove("hot");
        });
    }

    schedActionSelect.addEventListener("mousedown", function (evt) {
        if (evt.target && evt.target.closest("popup")) return;
        if (evt.button === 2) return;
        evt.preventDefault();
        if (schedActionPopup.state.popup) {
            schedActionPopup.state.popup = false;
            return;
        }
        if (Date.now() - schedSelectDismissedTime < 150) return;
        schedActionPopup.style.width = schedActionSelect.offsetWidth + "px";
        schedActionSelect.classList.add("open");
        schedActionSelect.getBoundingClientRect();
        schedActionSelect.popup(schedActionPopup, "bottom-left");
    });
    schedActionSelect.addEventListener("popupdismissed", function () {
        schedSelectDismissedTime = Date.now();
        schedActionSelect.classList.remove("open");
    });
    schedActionPopup.addEventListener("mousedown", function (evt) {
        evt.stopPropagation();
    });
    schedActionPopup.addEventListener("mouseup", function (evt) {
        if (evt.button === 2) return;
        var item = evt.target.closest(".option-item");
        if (!item) return;
        evt.preventDefault();
        evt.stopPropagation();
        schedActionVal = parseInt(item.getAttribute("data-val"), 10) || 0;
        syncSchedActionSelect();
        schedActionPopup.state.popup = false;
    });

    function openScheduleModal() {
        schedTip.style.display = "none";
        document.getElementById("schedHour").value = "0";
        document.getElementById("schedMin").value = "0";
        document.getElementById("schedSec").value = "0";
        syncSchedActionSelect();
        renderScheduleList();
        modalSchedule.classList.add("active");
    }

    function handleClockMenuClick(evt) {
        var item = evt.target.closest("li.pop-item");
        if (!item) return;

        var afterAttr = item.getAttribute("data-after");
        if (afterAttr !== null && afterAttr !== "") {
            evt.stopPropagation();
            var chosen = parseInt(afterAttr, 10);
            var cur = Number(appState.afterDoneAction) || 0;
            var next = (chosen === cur) ? 0 : chosen;
            appState.afterDoneAction = next;
            refreshAfterDoneSubMenu();
            updateClockBtnBadge();
            clockMenuPopup.state.popup = false;
            if (typeof nativeSetAfterDone === "function") {
                nativeSetAfterDone(next);
            }
            if (next > 0) showToast("已设置下载完成后：" + afterDoneNames[next]);
            else showToast("已取消下载完成后动作");
            return;
        }

        if (item.getAttribute("data-clock") === "schedule") {
            evt.stopPropagation();
            clockMenuPopup.state.popup = false;
            openScheduleModal();
        }
    }

    clockMenuPopup.addEventListener("click", handleClockMenuClick);
    afterDoneSubPopup.addEventListener("click", handleClockMenuClick);

    document.getElementById("btnCloseSchedule").addEventListener("click", function () {
        closeModalOverlay(modalSchedule);
    });

    document.getElementById("btnAddSchedule").addEventListener("click", function () {
        var h = parseInt(document.getElementById("schedHour").value, 10) || 0;
        var m = parseInt(document.getElementById("schedMin").value, 10) || 0;
        var s = parseInt(document.getElementById("schedSec").value, 10) || 0;
        if (h < 0) h = 0;
        if (m < 0) m = 0;
        if (s < 0) s = 0;
        var totalSec = h * 3600 + m * 60 + s;
        if (totalSec <= 0) {
            schedTip.innerText = "请填写大于 0 秒的倒计时时间";
            schedTip.style.display = "block";
            return;
        }
        schedTip.style.display = "none";
        var action = schedActionVal;
        if (typeof nativeAddSchedule === "function") {
            nativeAddSchedule({ seconds: totalSec, action: action });
        }
        document.getElementById("schedHour").value = "0";
        document.getElementById("schedMin").value = "0";
        document.getElementById("schedSec").value = "0";
        showToast("已添加计划任务：" + formatRemain(totalSec) + " 后" + (schedActionNames[action] || ""));
    });

    document.getElementById("schedList").addEventListener("click", function (evt) {
        var btn = evt.target.closest(".sched-row-del");
        if (!btn) return;
        var sid = parseInt(btn.getAttribute("data-sid"), 10);
        if (sid > 0 && typeof nativeRemoveSchedule === "function") {
            nativeRemoveSchedule(sid);
        }
    });

    setInterval(function () {
        if (!appState.schedules || appState.schedules.length === 0) return;
        for (var i = 0; i < appState.schedules.length; i++) {
            if (appState.schedules[i].remainSec > 0) {
                appState.schedules[i].remainSec -= 1;
            }
        }
        if (modalSchedule.classList.contains("active")) {
            renderScheduleList();
        }
    }, 1000);

    // -------------------------------------------------------------------------
    // 更多菜单及子菜单
    // -------------------------------------------------------------------------
    var btnMore = document.getElementById("btnMore");
    var moreMenuPopup = document.getElementById("moreMenuPopup");
    var sortSubPopup = document.getElementById("sortSubPopup");

    function refreshMoreMenuState() {
        var targetIndices = getTargetIndicesForBatch();
        var trashCount = (appState.lists[2] || []).length;
        var miPerm = document.getElementById("miPermDelete");
        if (targetIndices.length > 0 || (activeCategory === 2 && trashCount > 0)) {
            miPerm.removeAttribute("disabled");
        } else {
            miPerm.setAttribute("disabled", "");
        }
        document.getElementById("chkMulti").innerText = multiSelectMode ? "✓" : "";
    }

    function refreshSortSubMenu() {
        var fields = appState.settings.sortFields || [0, 0, 0];
        var ascs = appState.settings.sortAscs || [true, true, true];
        var sf = Number(fields[activeCategory]) || 0;
        var arrow = (ascs[activeCategory] !== false) ? "↑" : "↓";
        sortSubPopup.querySelectorAll(".pop-item[data-sort]").forEach(function (el) {
            var val = parseInt(el.getAttribute("data-sort"), 10);
            var chk = el.querySelector(".pop-check");
            chk.innerText = (val === sf) ? ("✓ " + arrow) : "";
        });
    }

    function refreshSeqSubMenu() {
        var mc = appState.settings.maxConcurrent || 0;
        seqSubPopup.querySelectorAll(".pop-item[data-seq]").forEach(function (el) {
            var val = parseInt(el.getAttribute("data-seq"), 10);
            var chk = el.querySelector(".pop-check");
            chk.innerText = (val === mc) ? "✓" : "";
        });
    }

    function resetPopupItemsState(popupEl) {
        popupEl.querySelectorAll(".pop-item").forEach(function (el) {
            el.state.hover = false;
            el.state.active = false;
            el.state.focus = false;
        });
    }

    function openMoreMenu() {
        refreshMoreMenuState();
        refreshSortSubMenu();
        resetPopupItemsState(moreMenuPopup);
        btnMore.classList.add("open");
        btnMore.getBoundingClientRect();
        btnMore.popup(moreMenuPopup, { anchorAt: 3, popupAt: 9 });
    }

    btnMore.addEventListener("mousedown", function (evt) {
        if (evt.target && evt.target.closest("menu, popup")) return;
        if (evt.button !== 1 && evt.button !== 0) return;
        evt.preventDefault();
        if (moreMenuPopup.state.popup) {
            moreMenuPopup.state.popup = false;
            return;
        }
        if (Date.now() - moreDismissedTime < 150) return;
        openMoreMenu();
    });

    function onMorePopupDismissed() {
        btnMore.classList.remove("open");
        moreDismissedTime = Date.now();
    }

    btnMore.addEventListener("popupdismissed", onMorePopupDismissed);
    moreMenuPopup.addEventListener("popupdismissed", onMorePopupDismissed);

    moreMenuPopup.addEventListener("mousedown", function (evt) {
        evt.stopPropagation();
    });

    document.getElementById("miSortEntry").addEventListener("mouseenter", function () {
        refreshSortSubMenu();
    });

    // Sciter 原生 <menu> 的 <li> 点击触发 click 事件（二级子菜单由引擎自动悬停展开）
    moreMenuPopup.addEventListener("click", function (evt) {
        var item = evt.target.closest("li.pop-item");
        if (!item || item.hasAttribute("disabled")) return;

        var sortAttr = item.getAttribute("data-sort");
        if (sortAttr !== null && sortAttr !== "") {
            var sortField = parseInt(sortAttr, 10);
            var fields = appState.settings.sortFields || [0, 0, 0];
            var ascs = appState.settings.sortAscs || [true, true, true];
            var curField = Number(fields[activeCategory]) || 0;
            var curAsc = ascs[activeCategory] !== false;
            var asc = (curField === sortField) ? !curAsc : true;
            moreMenuPopup.state.popup = false;
            if (typeof nativeSetSort === "function") {
                nativeSetSort({ cat: activeCategory, field: sortField, asc: asc });
            }
            return;
        }

        var cmd = item.getAttribute("data-cmd");
        if (!cmd) return;
        moreMenuPopup.state.popup = false;

        if (cmd === "perm-delete") {
            var targetIndices = getTargetIndicesForBatch();
            if (targetIndices.length > 0) {
                openConfirmDeleteModal(activeCategory, targetIndices, false);
            } else if (activeCategory === 2 && (appState.lists[2] || []).length > 0) {
                openConfirmDeleteModal(2, [], true);
            }
        } else if (cmd === "toggle-multi") {
            multiSelectMode = !multiSelectMode;
            if (!multiSelectMode) checkedIds = {};
            renderAll();
        } else if (cmd === "open-settings") {
            openSettingsModal();
        } else if (cmd === "open-about") {
            if (typeof nativeOpenAbout === "function") {
                nativeOpenAbout();
            }
        } else if (cmd === "quit-app") {
            if (typeof nativeQuit === "function") {
                nativeQuit();
            }
        }
    });

    // -------------------------------------------------------------------------
    // 新建任务模态窗与分裂按钮
    // -------------------------------------------------------------------------
    var modalNewTask = document.getElementById("modalNewTask");
    var newTaskInput = document.getElementById("newTaskInput");
    var newTaskPlaceholder = document.getElementById("newTaskPlaceholder");
    var newTaskTip = document.getElementById("newTaskTip");

    function syncNewTaskPlaceholder() {
        if (!newTaskPlaceholder) return;
        newTaskPlaceholder.style.display = (newTaskInput.value && newTaskInput.value.length > 0) ? "none" : "block";
    }
    newTaskInput.addEventListener("input", syncNewTaskPlaceholder);
    newTaskInput.addEventListener("change", syncNewTaskPlaceholder);
    if (newTaskPlaceholder) {
        newTaskPlaceholder.addEventListener("mousedown", function (evt) {
            if (evt.button !== 2) {
                evt.preventDefault();
                newTaskInput.focus();
            }
        });
    }
    var btnDownloadSplit = document.getElementById("btnDownloadSplit");
    var splitDownloadWrap = document.getElementById("splitDownloadWrap");
    var newTaskSplitPopup = document.getElementById("newTaskSplitPopup");
    var modalDuplicate = document.getElementById("modalDuplicateTask");
    var dupTaskMsg = document.getElementById("dupTaskMsg");
    var pendingDupContext = null; // { mode: "sync"|"async", urlsText, startNow, taskId }

    function openDuplicateModal(fileName, dupCount, ctx) {
        pendingDupContext = ctx;
        if (dupCount && dupCount > 1) {
            dupTaskMsg.innerText = "检测到“" + (fileName || "") + "”等 " + dupCount + " 个同名任务或本地已存在文件，是要重新下载还是自动重命名？";
        } else {
            dupTaskMsg.innerText = "检测到已存在同名任务或本地文件“" + (fileName || "") + "”，是要重新下载还是自动重命名？";
        }
        modalDuplicate.classList.add("active");
    }

    window.onAsyncDuplicateDetected = function (info) {
        if (!info || !info.id) return;
        try {
            openDuplicateModal(info.fileName || "", 1, {
                mode: "async",
                taskId: info.id
            });
        } catch (e) {}
    };

    function resolveDuplicateChoice(action) {
        var ctx = pendingDupContext;
        pendingDupContext = null;
        closeModalOverlay(modalDuplicate);
        if (!ctx) return;

        if (ctx.mode === "sync") {
            if (action === "cancel") return;
            submitNewTasks(ctx.startNow, action, ctx.urlsText);
        } else if (ctx.mode === "async") {
            if (typeof nativeResolveAsyncDup === "function") {
                nativeResolveAsyncDup({ id: ctx.taskId, action: action });
            }
        }
    }

    document.getElementById("btnCloseDup").addEventListener("click", function () {
        resolveDuplicateChoice("cancel");
    });
    document.getElementById("btnCancelDup").addEventListener("click", function () {
        resolveDuplicateChoice("cancel");
    });
    document.getElementById("btnAutoRenameDup").addEventListener("click", function () {
        resolveDuplicateChoice("rename");
    });
    document.getElementById("btnRedownloadDup").addEventListener("click", function () {
        resolveDuplicateChoice("redownload");
    });

    function submitNewTasks(startNow, dupAction, overrideText) {
        var text = (overrideText !== undefined) ? overrideText : (newTaskInput.value || "");
        if (typeof nativeAddTasks !== "function") return;
        var res = nativeAddTasks({
            urlsText: text,
            startNow: !!startNow,
            dupAction: dupAction || ""
        });
        if (res && res.needConfirmDup) {
            closeModalOverlay(modalNewTask);
            openDuplicateModal(res.dupFileName || "", res.dupCount || 1, {
                mode: "sync",
                urlsText: text,
                startNow: !!startNow
            });
            return;
        }
        if (!res || res.added <= 0) {
            newTaskTip.innerText = res && res.invalid > 0
                ? "未检测到有效的 http:// 或 https:// 下载链接"
                : "请输入至少一个有效的下载链接";
            newTaskTip.style.display = "block";
            return;
        }
        closeModalOverlay(modalNewTask);
        switchCategory(0);
        if (!startNow) {
            showToast("已添加到列表（手动下载，暂不开始）");
        } else if (res.invalid > 0) {
            showToast("已添加 " + res.added + " 个任务，忽略 " + res.invalid + " 行无效链接");
        }
    }

    document.getElementById("btnCloseNewTask").addEventListener("click", function () {
        closeModalOverlay(modalNewTask);
    });

    document.getElementById("btnDownloadNow").addEventListener("click", function () {
        submitNewTasks(true);
    });

    btnDownloadSplit.addEventListener("mousedown", function (evt) {
        if (evt.target && evt.target.closest("popup")) return;
        if (evt.button !== 1 && evt.button !== 0) return;
        evt.preventDefault();
        if (newTaskSplitPopup.state.popup) {
            newTaskSplitPopup.state.popup = false;
            return;
        }
        if (Date.now() - splitDismissedTime < 150) return;
        resetPopupItemsState(newTaskSplitPopup);
        newTaskSplitPopup.style.width = splitDownloadWrap.offsetWidth + "px";
        splitDownloadWrap.getBoundingClientRect();
        splitDownloadWrap.popup(newTaskSplitPopup, { anchorAt: 1, popupAt: 7 });
    });

    function onSplitPopupDismissed() {
        splitDismissedTime = Date.now();
    }
    splitDownloadWrap.addEventListener("popupdismissed", onSplitPopupDismissed);
    newTaskSplitPopup.addEventListener("popupdismissed", onSplitPopupDismissed);

    newTaskSplitPopup.addEventListener("mousedown", function (evt) {
        evt.stopPropagation();
    });
    document.getElementById("btnManualDownload").addEventListener("mouseup", function (evt) {
        if (evt.button === 2) return;
        evt.preventDefault();
        evt.stopPropagation();
        newTaskSplitPopup.state.popup = false;
        submitNewTasks(false);
    });

    // -------------------------------------------------------------------------
    // 彻底删除确认模态窗
    // -------------------------------------------------------------------------
    var modalConfirm = document.getElementById("modalConfirmDelete");

    document.getElementById("btnCloseConfirm").addEventListener("click", function () {
        closeModalOverlay(modalConfirm);
    });
    document.getElementById("btnCancelConfirm").addEventListener("click", function () {
        closeModalOverlay(modalConfirm);
    });
    document.getElementById("btnOkConfirm").addEventListener("click", function () {
        var delFile = !!document.getElementById("chkDeleteLocalFile").checked;
        if (pendingDeleteEmptyTrash) {
            callNativeTaskAction({ cmd: "emptyTrash", cat: 2, indices: [], deleteFile: delFile });
        } else if (pendingDeleteIndices.length > 0) {
            callNativeTaskAction({ cmd: "deletePerm", cat: pendingDeleteCat, indices: pendingDeleteIndices, deleteFile: delFile });
        }
        checkedIds = {};
        selectedIds = {};
        selectedId = 0;
        closeModalOverlay(modalConfirm);
    });

    // -------------------------------------------------------------------------
    // 初始化拉取一次状态
    // -------------------------------------------------------------------------
    setTimeout(function () {
        if (typeof nativeGetInitState === "function") {
            var initData = nativeGetInitState();
            if (initData) window.onAppStateSync(initData);
        }
    }, 0);

    // 自绘编辑框右键菜单（用于新建任务多行输入框）
    (function initTextContextMenu() {
        var ta = document.getElementById("newTaskInput");
        var menu = document.getElementById("textContextMenu");
        if (!ta || !menu) return;
        var activeSnap = null;
        var lastSnap = null;
        var executing = false;
        var cmds = {
            "undo": "edit:undo", "cut": "edit:cut", "copy": "edit:copy",
            "paste": "edit:paste", "delete": "edit:delete-next", "select-all": "edit:selectall"
        };
        function getApi() { return ta.textarea || ta.edit; }
        function capture() {
            var api = getApi();
            var s = { text: api.selectionText || "", start: api.selectionStart, end: api.selectionEnd };
            lastSnap = s;
            return s;
        }
        function canRun(cmd) {
            var hasSel = activeSnap.text.length > 0;
            if (cmd === "copy") return hasSel;
            if (cmd === "select-all") return ta.value.length > 0;
            if (cmd === "cut" || cmd === "delete") return hasSel;
            if (cmd === "undo") return ta.hasAttribute("data-can-undo");
            try {
                if (typeof ta.checkCommand === "function") return (ta.checkCommand(cmds[cmd]) & 0x02) === 0;
            } catch (e) {}
            return true;
        }
        menu.addEventListener("popupdismissed", function () {
            if (!executing && !ta.state.focus) {
                var s = capture();
                getApi().selectRange(s.end, s.end);
            }
        });
        menu.addEventListener("mousedown", function (evt) { evt.stopPropagation(); });
        menu.addEventListener("mouseup", function (evt) {
            if (evt.button === 2) return;
            var item = evt.target.closest(".context-command-item");
            if (!item || item.hasAttribute("disabled")) return;
            evt.preventDefault();
            evt.stopPropagation();
            executing = true;
            var cmd = item.getAttribute("data-command");
            var api = getApi();
            var exec = typeof ta.execCommand === "function"
                ? ta.execCommand.bind(ta)
                : (typeof ta.executeCommand === "function" ? ta.executeCommand.bind(ta) : null);
            if (cmd !== "copy") {
                ta.focus();
                api.selectRange(activeSnap.start, activeSnap.end);
            }
            if (cmd === "cut" && exec) exec("edit:cut");
            else if (cmd === "delete" && ta.textarea) ta.textarea.removeText();
            else if (cmd === "copy" && exec) exec("edit:copy");
            else if (cmd === "select-all") api.selectAll();
            else if (exec) exec(cmds[cmd]);
            menu.state.popup = false;
            if (cmd === "copy") ta.state.focus = true;
            syncNewTaskPlaceholder();
            executing = false;
        });
        ta.addEventListener("keyup", capture);
        ta.addEventListener("input", function () { ta.setAttribute("data-can-undo", "true"); capture(); });
        ta.addEventListener("mouseup", function (evt) { if (evt.button !== 2) capture(); });
        ta.addEventListener("mousedown", function (evt) {
            if (evt.button !== 2) return;
            evt.preventDefault();
            evt.stopPropagation();
            ta.focus();
            ta.state.focus = true;
            var curSel = getApi().selectionText || "";
            activeSnap = curSel.length > 0 ? capture() : (lastSnap || capture());
            menu.querySelectorAll(".context-command-item").forEach(function (it) {
                if (canRun(it.getAttribute("data-command"))) it.removeAttribute("disabled");
                else it.setAttribute("disabled", "");
            });
            var x = evt.windowX || evt.clientX || 0;
            var y = evt.windowY || evt.clientY || 0;
            document.body.popup(menu, { anchorAt: 7, popupAt: 7, x: x, y: y });
        });
        ta.addEventListener("contextmenu", function (evt) { evt.preventDefault(); evt.stopPropagation(); });
    })();
})();
