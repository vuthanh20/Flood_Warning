/* The Sites copy opts in before loading this file. Production uses Firebase. */
window.createFloodPreviewDatabase = function () {
    const listeners = [];
    const data = { nguong_canh_bao: {}, canh_bao: {}, lich_su: {} };
    const formatTime = (date) => {
        const pad = n => String(n).padStart(2, '0');
        return `${pad(date.getHours())}:${pad(date.getMinutes())}:${pad(date.getSeconds())} - ${pad(date.getDate())}/${pad(date.getMonth()+1)}/${date.getFullYear()}`;
    };
    for (const [index, id] of ['tram_do_1', 'tram_do_2'].entries()) {
        data.nguong_canh_bao[id] = { nguy_hiem: 12 };
        data.canh_bao[id] = { trang_thai: false };
        data.lich_su[id] = {};
        const samples = [3.1, 3.5, 4.2, 5.0, 5.7, 6.9, 8.1, 9.4, 10.6, 11.7, 12.0, 12.7, 13.4, 14.1, 13.3, 12.1, 11.5, 10.7, 9.8, 9.1];
        samples.forEach((level, i) => {
            const timestamp = Date.now() - (samples.length - 1 - i) * 60000;
            data.lich_su[id]['sample_' + i] = { muc_nuoc: +(level + index * 0.2).toFixed(1), timestamp, thoi_gian_rtc: formatTime(new Date(timestamp)), trang_thai: level >= 12 ? 'Nguy hiem' : 'An toan' };
        });
        data[id] = { muc_nuoc: samples.at(-1) + index * 0.2 };
    }
    const parts = path => path.split('/').filter(Boolean);
    const get = path => parts(path).reduce((obj, key) => obj?.[key], data) ?? null;
    const notify = () => listeners.forEach(({ path, fn }) => queueMicrotask(() => fn({ val: () => structuredClone(get(path)) })));
    const assign = (path, value) => {
        const keys = parts(path);
        const last = keys.pop();
        const parent = keys.reduce((obj, key) => obj[key] ??= {}, data);
        if (value === null) delete parent[last]; else parent[last] = value;
    };
    return {
        ref(path) {
            return {
                on(event, fn) { listeners.push({ path, fn }); queueMicrotask(() => fn({ val: () => structuredClone(get(path)) })); },
                async set(value) { assign(path, value); notify(); },
                async update(values) { Object.entries(values).forEach(([key, value]) => assign(path + '/' + key, value)); notify(); }
            };
        },
        setPreviewLevel(level, id) {
            if (!data[id]) return;
            const danger = level >= data.nguong_canh_bao[id].nguy_hiem;
            data[id].muc_nuoc = level;
            data.canh_bao[id].trang_thai = danger;
            const timestamp = Date.now();
            data.lich_su[id]['preview_' + timestamp] = { muc_nuoc: level, timestamp, thoi_gian_rtc: formatTime(new Date(timestamp)), trang_thai: danger ? 'Nguy hiem' : 'An toan' };
            notify();
        }
    };
};
