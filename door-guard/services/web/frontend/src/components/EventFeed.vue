<!--
  EventFeed.vue — 实时门禁事件列表

  只负责渲染传入的事件数组（最新的在最前），不做数据获取：数据来自
  stores/events（WebSocket），保证"演示组件"可单独测、可复用。
  视觉用"状态点 + 姓名/方式 + 结果徽章 + 时间"，颜色不是唯一信息来源。
-->
<script setup>
import StatusPill from './StatusPill.vue'
import { isPass } from '../utils/format'

defineProps({
  items: { type: Array, required: true },
  emptyText: { type: String, default: '等待验证事件…' },
})
</script>

<template>
  <div class="feed" aria-live="polite">
    <p v-if="!items.length" class="feed__empty">{{ emptyText }}</p>
    <article
      v-for="ev in items"
      :key="ev.id ?? ev.ts"
      class="ev"
      :class="isPass(ev.result) ? 'ev--ok' : 'ev--err'"
    >
      <span class="ev__dot" aria-hidden="true"></span>
      <div class="ev__main">
        <div class="ev__line">
          <span class="ev__name">{{ ev.user_name || '陌生人' }}</span>
          <span class="ev__time">{{ ev.time }}</span>
        </div>
        <div class="ev__meta small muted">
          {{ ev.user_id ? `ID ${ev.user_id} · ` : '' }}{{ ev.method_name }}
        </div>
      </div>
      <StatusPill
        class="ev__pill"
        :kind="isPass(ev.result) ? 'pass' : 'deny'"
        :label="isPass(ev.result) ? '通过' : '拒绝'"
      />
    </article>
  </div>
</template>

<style scoped>
.feed {
  display: flex;
  flex-direction: column;
  max-height: 340px;
  overflow: auto;
}
.feed__empty {
  margin: 0;
  padding: 22px 0;
  text-align: center;
  color: var(--muted);
  font-size: 13px;
}
.ev {
  display: flex;
  align-items: flex-start;
  gap: 11px;
  padding: 11px 0;
  border-bottom: 1px dashed var(--line);
  font-size: 13px;
}
.ev:last-child {
  border-bottom: 0;
}
.ev__dot {
  width: 7px;
  height: 7px;
  margin-top: 7px;
  border-radius: 50%;
  flex: none;
  background: var(--ok);
  box-shadow: 0 0 0 3px var(--ok-bg);
}
.ev--err .ev__dot {
  background: var(--err);
  box-shadow: 0 0 0 3px var(--err-bg);
}
.ev__main {
  flex: 1;
  min-width: 0;
}
.ev__line {
  display: flex;
  align-items: baseline;
  justify-content: space-between;
  gap: 10px;
}
.ev__name {
  font-weight: 600;
  color: var(--text);
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}
.ev__time {
  flex: none;
  font-size: 11.5px;
  color: var(--muted);
  font-variant-numeric: tabular-nums;
}
.ev__meta {
  margin-top: 1px;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}
.ev__pill {
  margin-top: 1px;
  flex: none;
}
</style>