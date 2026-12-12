<!--
  DataTable.vue — 轻量数据表

  columns: [{key,label,width?}]；行内容默认直出，需要徽章这类富渲染时用作用域插槽
  #cell-<key>（例如 <template #cell-result="{row}">）。
  加载/空态也在组件内，避免每个页面各写一遍骨架。
  表格只做横向滚动，不做卡片化：390px 下保持列语义，靠滚动查看完整行。
-->
<script setup>
defineProps({
  columns: { type: Array, required: true },
  rows: { type: Array, required: true },
  rowKey: { type: String, default: 'id' },
  loading: { type: Boolean, default: false },
  emptyText: { type: String, default: '没有数据' },
  bare: { type: Boolean, default: false },
})
</script>

<template>
  <div class="wrap" :class="{ 'wrap--bare': bare }">
    <table class="tbl">
      <thead>
        <tr>
          <th v-for="c in columns" :key="c.key" :style="c.width ? { width: c.width } : null">
            {{ c.label }}
          </th>
        </tr>
      </thead>
      <tbody>
        <tr v-if="loading">
          <td :colspan="columns.length" class="tbl__empty">查询中…</td>
        </tr>
        <tr v-else-if="!rows.length">
          <td :colspan="columns.length" class="tbl__empty">{{ emptyText }}</td>
        </tr>
        <tr v-for="(row, i) in rows" v-else :key="row[rowKey] ?? i" class="tbl__row">
          <td v-for="c in columns" :key="c.key">
            <slot :name="`cell-${c.key}`" :row="row">{{ row[c.key] }}</slot>
          </td>
        </tr>
      </tbody>
    </table>
  </div>
</template>

<style scoped>
.wrap {
  overflow-x: auto;
  border: 1px solid var(--line);
  border-radius: 12px;
  -webkit-overflow-scrolling: touch;
}
.wrap--bare {
  border: 0;
  border-radius: 0;
}
.tbl {
  width: 100%;
  border-collapse: collapse;
  font-size: 13px;
}
.tbl th {
  position: sticky;
  top: 0;
  z-index: 1;
  padding: 11px 16px;
  text-align: left;
  font-size: 11px;
  font-weight: 650;
  letter-spacing: 0.05em;
  text-transform: uppercase;
  white-space: nowrap;
  color: var(--muted);
  background: var(--surface-2);
  border-bottom: 1px solid var(--line);
}
.tbl td {
  height: 58px;
  padding: 0 16px;
  border-top: 1px solid var(--line);
  vertical-align: middle;
}
.tbl tbody tr:first-child td {
  border-top: 0;
}
@media (hover: hover) and (pointer: fine) {
  .tbl__row:hover {
    background: var(--surface-2);
  }
}
.tbl__empty {
  height: auto;
  padding: 32px 16px;
  text-align: center;
  color: var(--muted);
}
</style>