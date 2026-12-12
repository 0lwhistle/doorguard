<!--
  StatusPill.vue — 状态徽章（通过/拒绝/中性）
-->
<script setup>
defineProps({
  kind: { type: String, default: 'pass' }, // pass | deny | neutral
  label: { type: String, required: true },
})
</script>

<template>
  <span class="res" :class="`res--${kind}`">
    <i class="res__dot" aria-hidden="true"></i>{{ label }}
  </span>
</template>

<style scoped>
.res {
  display: inline-flex;
  align-items: center;
  gap: 5px;
  padding: 3px 9px;
  border-radius: var(--radius-pill);
  font-size: 11.5px;
  font-weight: 600;
  line-height: 1.4;
  white-space: nowrap;
}
.res__dot {
  width: 5px;
  height: 5px;
  border-radius: 50%;
  background: currentColor;
}
.res--pass {
  background: var(--ok-bg);
  color: var(--ok-text);
}
.res--deny {
  background: var(--err-bg);
  color: var(--err-text);
}
.res--neutral {
  background: var(--primary-light);
  color: var(--primary-deep);
}
.res--info {
  background: var(--primary-light);
  color: var(--primary-deep);
}
.res--danger {
  background: var(--err-bg);
  color: var(--err-text);
}
</style>