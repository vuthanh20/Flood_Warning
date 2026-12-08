(function (root) {
    'use strict';
    const DEFAULT_DANGER_CM = 12;
    function numeric(value) {
        if (value === null || value === undefined || typeof value === 'boolean' || (typeof value === 'string' && !value.trim())) return NaN;
        return Number(value);
    }
    function threshold(value) {
        const number = numeric(value);
        return Number.isFinite(number) && number > 0 ? number : DEFAULT_DANGER_CM;
    }
    function classify(value, danger) {
        const number = numeric(value);
        if (!Number.isFinite(number) || number < 0) return 'unknown';
        return number >= threshold(danger) ? 'danger' : 'safe';
    }
    const api = { DEFAULT_DANGER_CM, threshold, classify };
    if (typeof module !== 'undefined' && module.exports) module.exports = api;
    else root.FloodLevel = api;
})(typeof window !== 'undefined' ? window : globalThis);
