#!/usr/bin/env node
/**
 * OFD 文档/记忆 token 预算红线检查（2026-11-28 token 瘦身轮新增；2026-11-28 辩论宪法 13 落地：检查对象外置项目配置）。
 *
 *   node scripts/doc-budget.mjs          # EXIT 0=达标，1=违例（列出清单+修法）
 *
 * 检查对象一律来自 <仓库根>/doc-budget.config.json（缺配置=EXIT 1，禁止源码硬编码——
 * work-playbooks 宪法 13：「每项目必须有 token 预算红线+机检脚本，检查对象须以项目配置显式声明」）。
 * config schema：{ sizeRules:[{path,max,hint}], transcriptScanDirs:[..], dupeChecks:[{path,pattern}] }
 * 「## 发言记录」探针通用：存活声明面 .md 禁发言记录（只落 docs/archive/）；标题唯一性=插条目事故探针。
 * 归档=git 全历史仍在（git log --follow）。deploy 不设硬门；运行时机=OFD_DOCS 收尾 / OFD_DEV gate。
 */
import { readdirSync, readFileSync, statSync } from 'node:fs';
import { join, dirname, isAbsolute, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = join(dirname(fileURLToPath(import.meta.url)), '..');

function loadConfig() {
  const cfgPath = join(ROOT, 'doc-budget.config.json');
  try {
    return JSON.parse(readFileSync(cfgPath, 'utf8'));
  } catch {
    console.error(
      `doc-budget：缺 ${cfgPath} ——检查对象须以项目配置显式声明（work-playbooks 宪法 13），拒绝源码硬编码。`
    );
    process.exit(1);
  }
}

const cfg = loadConfig();
const abs = (p) => {
  if (isAbsolute(p)) return p;
  // Windows 盘符绝对路径在 WSL/Linux 下转 /mnt/<drive>/...（2026-12-15：修复 WSL 跑 dg-verify 时记忆文件预算被静默跳过）
  if (/^[A-Za-z]:[\\/]/.test(p)) {
    if (process.platform === 'win32') return p;
    return `/mnt/${p[0].toLowerCase()}/${p.slice(3).replace(/\\/g, '/')}`;
  }
  return join(ROOT, p);
};

function liveMdFiles() {
  const out = [];
  const walk = (dir) => {
    let entries;
    try {
      entries = readdirSync(dir, { withFileTypes: true });
    } catch {
      return;
    }
    for (const e of entries) {
      if (e.isDirectory()) walk(join(dir, e.name));
      else if (/\.md$/.test(e.name)) out.push(join(dir, e.name));
    }
  };
  for (const d of cfg.transcriptScanDirs ?? []) walk(abs(d));
  return out;
}

function duplicateHeadings(text, pattern) {
  const seen = new Map();
  const dupes = [];
  for (const line of text.split(/\r?\n/)) {
    if (pattern.test(line)) {
      const key = line.trim();
      seen.set(key, (seen.get(key) ?? 0) + 1);
      if (seen.get(key) === 2) dupes.push(key);
    }
  }
  return dupes;
}

function main() {
  const bad = [];

  for (const rule of cfg.sizeRules ?? []) {
    let size = -1;
    try {
      size = statSync(abs(rule.path)).size;
    } catch {
      continue; // 不存在=跳过不误报
    }
    if (size > rule.max) bad.push(`[SIZE] ${rule.path} = ${size}B > ${rule.max}B → ${rule.hint ?? ''}`);
  }

  for (const f of liveMdFiles()) {
    let text = '';
    try {
      text = readFileSync(f, 'utf8');
    } catch {
      continue;
    }
    if (/^## 发言记录/m.test(text)) {
      bad.push(`[TRANSCRIPT] ${f} 含「## 发言记录」→ 只落 docs/archive/，存活面保留共识清单+R{n}`);
    }
  }

  for (const c of cfg.dupeChecks ?? []) {
    let text = '';
    try {
      text = readFileSync(abs(c.path), 'utf8');
      const dupes = duplicateHeadings(text, new RegExp(c.pattern, 'm'));
      if (dupes.length > 0) {
        bad.push(`[DUPE] ${c.path} 重复标题 ×${dupes.length}：${dupes.slice(0, 3).join(' | ')}`);
      }
    } catch {
      /* 文件不存在跳过 */
    }
  }

  if (bad.length > 0) {
    console.error(`doc-budget：${bad.length} 项违例`);
    for (const b of bad) console.error('  ' + b);
    process.exit(1);
  }
  console.log('doc-budget：全部红线达标 ✓');
}

main();
