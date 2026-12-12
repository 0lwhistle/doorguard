<!--
  ToastHost.vue — 提示容器（纯展示：只按 props 渲染）

  数据接线在 App.vue（它才是允许碰 store 的地方）：组件层一律 props/emits，
  这条纪律由 tests/web/frontend_check.py 自动检查。
  动效用 transition（可中断），不用 keyframes：连续弹两条时从当前值改道。
-->
<script setup>
defineProps({
  items: { type: Array, required: true },
})
</script>

<template>
  <div class="toasts" aria-live="polite">
    <transition-group name="toast">
      <div
        v-for="t in items"
        :key="t.id"
        class="toast"
        :class="[`toast--${t.kind}`, { 'toast--out': t.leaving }]"
      >
        <span class="toast__dot" aria-hidden="true"></span>
        <span>{{ t.message }}</span>
      </div>
    </transition-group>
  </div>
</template>

<style scoped>
.toasts {
  position: fixed;
  right: 18px;
  bottom: 18px;
  z-index: 50;
  display: flex;
  flex-direction: column;
  gap: 8px;
  pointer-events: none;
}
.toast {
  display: flex;
  align-items: flex-start;
  gap: 9px;
  min-width: 220px;
  max-width: min(360px, calc(100vw - 36px));
  padding: 12px 14px;
  border: 1px solid var(--line);
  border-radius: 12px;
  background: #fff;
  box-shadow: var(--shadow-md);
  font-size: 13px;
  line-height: 1.5;
  color: var(--text);
  pointer-events: auto;
  transition:
    opacity 160ms var(--ease-out),
    transform 160ms var(--ease-out);
}
.toast__dot {
  width: 7px;
  height: 7px;
  margin-top: 6px;
  flex: none;
  border-radius: 50%;
  background: var(--primary);
}
.toast--ok .toast__dot {
  background: var(--ok);
}
.toast--err .toast__dot {
  background: var(--err);
}
.toast--out {
  opacity: 0;
  transform: translateY(6px);
}
.toast-enter-from,
.toast-leave-to {
  opacity: 0;
  transform: translateY(8px);
}
.toast-enter-active,
.toast-leave-active {
  transition:
    opacity 160ms var(--ease-out),
    transform 160ms var(--ease-out);
}
@media (max-width: 520px) {
  .toasts {
    left: 12px;
    right: 12px;
    bottom: 12px;
  }
  .toast {
    min-width: 0;
    max-width: none;
  }
}
@media (prefers-reduced-motion: reduce) {
  .toast,
  .toast-enter-active,
  .toast-leave-active {
    transition: opacity 160ms;
  }
  .toast-enter-from,
  .toast-leave-to,
  .toast--out {
    transform: none;
  }
}
</style>