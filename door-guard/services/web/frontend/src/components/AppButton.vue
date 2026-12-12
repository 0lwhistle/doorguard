<!--
  AppButton.vue — 统一按钮（图标 + 文字 + loading）

  手感约定：
  - 按压反馈在 pointerdown 即时出现（:active，140ms），不等到 click；
  - hover 只在精确指针设备生效，触摸端不残留 hover 态；
  - 只过渡 transform / 背景 / 边框 / 阴影，不用 transition: all；
  - 键盘焦点用 3px 浅蓝 focus ring，不依赖浏览器默认 outline。
-->
<script setup>
import AppIcon from './AppIcon.vue'

const props = defineProps({
  variant: { type: String, default: 'primary' }, // primary | ghost | warn | danger
  size: { type: String, default: 'md' }, // md | sm
  icon: { type: String, default: '' },
  block: { type: Boolean, default: false },
  disabled: { type: Boolean, default: false },
  loading: { type: Boolean, default: false },
  type: { type: String, default: 'button' },
})

const emit = defineEmits(['click'])

function onClick(e) {
  if (props.disabled || props.loading) return
  emit('click', e)
}
</script>

<template>
  <button
    class="btn"
    :class="[`btn--${variant}`, `btn--${size}`, { 'btn--block': block }]"
    :disabled="disabled || loading"
    :aria-busy="loading || undefined"
    :type="type"
    @click="onClick"
  >
    <span v-if="loading" class="spinner" aria-hidden="true"></span>
    <AppIcon v-else-if="icon" :name="icon" :size="size === 'sm' ? 15 : 17" />
    <span class="btn__label"><slot /></span>
  </button>
</template>

<style scoped>
.btn {
  display: inline-flex;
  align-items: center;
  justify-content: center;
  gap: 7px;
  height: 38px;
  padding: 0 14px;
  border: 1px solid transparent;
  border-radius: 9px;
  font: inherit;
  font-size: 13px;
  font-weight: 600;
  line-height: 1;
  white-space: nowrap;
  cursor: pointer;
  touch-action: manipulation;
  color: #fff;
  background: var(--primary);
  box-shadow: 0 1px 2px rgba(37, 99, 235, 0.24);
  transition:
    background 160ms var(--ease-out),
    border-color 160ms var(--ease-out),
    box-shadow 160ms var(--ease-out),
    transform var(--dur-press) var(--ease-out);
}
.btn--sm {
  height: 32px;
  padding: 0 11px;
  font-size: 12.5px;
  border-radius: 8px;
}
.btn--block {
  width: 100%;
}
.btn:active:not(:disabled) {
  transform: scale(0.98);
}
.btn:disabled {
  opacity: 0.5;
  cursor: not-allowed;
  transform: none;
  box-shadow: none;
}
.btn:focus-visible {
  outline: none;
  box-shadow: var(--focus-ring);
}
.btn--ghost {
  background: #fff;
  color: var(--muted);
  border-color: var(--line-strong);
  box-shadow: none;
}
.btn--warn {
  background: var(--warn-strong);
  color: #fff;
  box-shadow: none;
}
.btn--danger {
  background: var(--err-strong);
  color: #fff;
  box-shadow: none;
}
.btn--danger-ghost {
  background: #fff;
  color: var(--err-text);
  border-color: var(--line);
  box-shadow: none;
}
@media (hover: hover) and (pointer: fine) {
  .btn--primary:hover:not(:disabled) {
    background: var(--primary-dark);
  }
  .btn--ghost:hover:not(:disabled) {
    background: var(--surface-2);
    color: var(--text);
  }
  .btn--warn:hover:not(:disabled) {
    background: var(--warn-deep);
  }
  .btn--danger:hover:not(:disabled) {
    background: var(--err-deep);
  }
  .btn--danger-ghost:hover:not(:disabled) {
    background: var(--err-bg);
    border-color: var(--err-bg);
  }
}
.btn__label:empty {
  display: none;
}
.spinner {
  width: 14px;
  height: 14px;
  flex: none;
  border-radius: 50%;
  border: 2px solid currentColor;
  border-top-color: transparent;
  opacity: 0.8;
  animation: spin 0.7s linear infinite;
}
/* 触屏命中区 ≥44px（视觉可以小，命中不能小） */
@media (pointer: coarse) {
  .btn,
  .btn--sm {
    height: 44px;
  }
}
</style>