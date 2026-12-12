<!--
  AppPager.vue — 分页控件（上一页/下一页 + 位置提示）

  文案保持 "第 x / y 页 · 共 n 条"：集成测试按这段文本断言分页接线。
-->
<script setup>
import AppButton from './AppButton.vue'

defineProps({
  page: { type: Number, required: true },
  pages: { type: Number, required: true },
  total: { type: Number, default: 0 },
})
const emit = defineEmits(['change'])
</script>

<template>
  <div class="pager">
    <span class="pager__text muted small">
      第 {{ page }} / {{ pages || 1 }} 页 · 共 {{ total }} 条
    </span>
    <div class="pager__btns">
      <AppButton
        variant="ghost"
        size="sm"
        icon="left"
        :disabled="page <= 1"
        @click="emit('change', page - 1)"
      >
        上一页
      </AppButton>
      <AppButton
        variant="ghost"
        size="sm"
        :disabled="page >= (pages || 1)"
        @click="emit('change', page + 1)"
      >
        下一页
      </AppButton>
    </div>
  </div>
</template>

<style scoped>
.pager {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 12px;
  padding-top: 14px;
  margin-top: 14px;
  border-top: 1px solid var(--line);
}
.pager__text {
  font-variant-numeric: tabular-nums;
}
.pager__btns {
  display: flex;
  gap: 6px;
}
@media (max-width: 520px) {
  .pager {
    align-items: flex-start;
    flex-direction: column;
  }
}
</style>