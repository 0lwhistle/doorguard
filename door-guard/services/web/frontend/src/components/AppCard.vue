<!--
  AppCard.vue — 内容卡片（标题 + 可选角标/操作 + 默认插槽）

  卡片是静态容器：不做 hover 抬升（非交互元素被鼠标带起来会让人误以为可点），
  也不做逐卡错峰入场（每次切页都在动，高频界面不需要装饰）。
-->
<script setup>
defineProps({
  title: { type: String, default: '' },
  index: { type: Number, default: 0 },
  span2: { type: Boolean, default: false },
  badge: { type: String, default: '' },
})
</script>

<template>
  <section class="card" :class="{ 'card--span2': span2 }">
    <header v-if="title || $slots.actions" class="card__head">
      <h2 v-if="title">{{ title }}</h2>
      <span v-if="badge" class="card__badge">{{ badge }}</span>
      <div class="card__actions"><slot name="actions" /></div>
    </header>
    <slot />
  </section>
</template>

<style scoped>
.card {
  min-width: 0;
  padding: 20px;
  background: var(--card);
  border: 1px solid var(--line);
  border-radius: var(--radius);
  box-shadow: var(--shadow);
}
.card--span2 {
  grid-column: span 2;
}
.card__head {
  display: flex;
  align-items: center;
  gap: 8px;
  margin-bottom: 14px;
}
.card__head h2 {
  font-size: 15px;
  font-weight: 650;
  letter-spacing: -0.01em;
}
.card__badge {
  font-size: 10.5px;
  font-weight: 650;
  letter-spacing: 0.04em;
  padding: 2px 7px;
  border-radius: var(--radius-pill);
  background: var(--err-bg);
  color: var(--err-text);
}
.card__actions {
  margin-left: auto;
  display: flex;
  align-items: center;
  gap: 8px;
}
@media (max-width: 820px) {
  .card--span2 {
    grid-column: span 1;
  }
}
</style>