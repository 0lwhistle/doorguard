<!--
  StatGrid.vue — 概览指标墙

  入参是纯数据 [{key,label,value,sub?,mono?,wide?,animated?}]；组件不认识"设备"
  这个概念，只负责排版。每张指标卡是独立白卡（与设计稿的 KPI 宫格一致）。
-->
<script setup>
import StatValue from './StatValue.vue'

defineProps({
  items: { type: Array, required: true },
})
</script>

<template>
  <div class="stats">
    <div
      v-for="item in items"
      :key="item.key"
      class="stat"
      :class="{ 'stat--wide': item.wide }"
    >
      <span class="stat__k">{{ item.label }}</span>
      <StatValue :value="item.value" :mono="item.mono" :animated="item.animated" />
      <span v-if="item.sub" class="stat__sub">{{ item.sub }}</span>
    </div>
  </div>
</template>

<style scoped>
.stats {
  display: grid;
  grid-template-columns: repeat(auto-fit, minmax(150px, 1fr));
  gap: 14px;
}
.stat {
  display: flex;
  flex-direction: column;
  gap: 2px;
  min-width: 0;
  padding: 15px 17px;
  border: 1px solid var(--line);
  border-radius: 14px;
  background: #fff;
}
.stat--wide {
  grid-column: span 2;
}
.stat__k {
  font-size: 12px;
  color: var(--muted);
}
.stat__sub {
  font-size: 11.5px;
  color: var(--muted);
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}
@media (max-width: 520px) {
  .stat--wide {
    grid-column: span 1;
  }
}
</style>