const { strict: assert } = require('node:assert');
const { threshold, classify } = require('../software/water-level.js');

assert.equal(classify(11.9, 12), 'safe');
assert.equal(classify(12, 12), 'danger');
assert.equal(classify(12.1, 12), 'danger');
assert.equal(classify(0, 12), 'safe');
assert.equal(classify('12.0', 12), 'danger');
for (const value of [undefined, null, '', ' ', false, NaN, Infinity, -1, 'invalid']) {
    assert.equal(classify(value, 12), 'unknown', `missing/invalid reading ${value}`);
}
for (const value of [undefined, null, '', 0, -12, Infinity, NaN, 'invalid']) {
    assert.equal(threshold(value), 12);
}
assert.equal(threshold('7.5'), 7.5);
assert.equal(classify(7.5, 7.5), 'danger');
assert.equal(classify(7.49, 7.5), 'safe');
console.log('Passed: threshold boundary, recovery, decimals, zero and invalid readings.');
