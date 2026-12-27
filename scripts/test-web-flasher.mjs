import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";

const htmlPath = process.argv[2] || "site/index.html";
const manifestPath = process.argv[3] || "site/firmware/manifest.json";
const html = fs.readFileSync(htmlPath, "utf8");

const ids = [...html.matchAll(/\bid="([^"]+)"/g)].map(match => match[1]);
assert.equal(new Set(ids).size, ids.length, "HTML contains duplicate element IDs");

const moduleScripts = [...html.matchAll(/<script type="module">([\s\S]*?)<\/script>/g)];
assert.equal(moduleScripts.length, 1, "Expected exactly one inline module script");
const moduleSource = moduleScripts[0][1].replace(/^\s*import\s+[^;]+;\s*/m, "");
assert.match(moduleScripts[0][1], /esptool-js@0\.8\.0/, "esptool-js dependency must be version-pinned");
assert.match(moduleScripts[0][1], /web-serial-polyfill@1\.0\.15/, "Android WebUSB fallback must be version-pinned");
new Function(moduleSource);

const referencedIds = [...moduleSource.matchAll(/\$\("([^"]+)"\)/g)].map(match => match[1]);
for (const id of referencedIds) assert.ok(ids.includes(id), "JavaScript references missing DOM id: " + id);

const manifest = JSON.parse(fs.readFileSync(manifestPath, "utf8"));
for (const target of ["ili9341", "st7789"]) {
  const files = manifest.targets?.[target]?.files;
  assert.ok(Array.isArray(files), "Missing firmware target: " + target);
  const expected = [
    [target + "/bootloader.bin", 0x1000],
    [target + "/partitions.bin", 0x8000],
    [target + "/boot_app0.bin", 0xe000],
    [target + "/firmware.bin", 0x10000],
  ];
  assert.equal(files.length, expected.length, target + ": unexpected firmware image count");
  for (let i = 0; i < expected.length; i++) {
    assert.equal(files[i].path, expected[i][0], target + ": unexpected image path");
    assert.equal(Number(files[i].address), expected[i][1], target + ": incorrect flash address");
    const imagePath = path.join(path.dirname(manifestPath), files[i].path);
    assert.ok(fs.statSync(imagePath).size > 0, "Missing or empty firmware image: " + imagePath);
  }
  const mergedPath = path.join(path.dirname(manifestPath), target, "merged.bin");
  assert.ok(fs.statSync(mergedPath).size > 0, "Missing or empty merged image: " + mergedPath);
}
const previewPath = path.join(path.dirname(htmlPath), "preview.html");
if (fs.existsSync(previewPath)) {
  const previewHtml = fs.readFileSync(previewPath, "utf8");
  const previewIds = [...previewHtml.matchAll(/\\bid="([^"]+)"/g)].map(match => match[1]);
  assert.equal(new Set(previewIds).size, previewIds.length, "Preview HTML contains duplicate element IDs");
  const previewScripts = [...previewHtml.matchAll(/<script(?:\\s[^>]*)?>([\\s\\S]*?)<\\/script>/g)];
  assert.ok(previewScripts.length > 0, "Preview page has no inline JavaScript to validate");
  for (const script of previewScripts) new Function(script[1]);
}
console.log("Web flasher checks passed: module syntax, DOM IDs, preview JavaScript syntax, manifest addresses, and all firmware images.");
