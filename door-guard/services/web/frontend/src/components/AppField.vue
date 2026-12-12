<!--
  AppField.vue — 表单字段（label + input/select + 错误/提示）

  受控组件：modelValue + update:modelValue，错误文案由调用方给（error），
  不在这里做业务校验（校验规则在服务端，前端只呈现结果）。
  输入高度 40/34，focus ring 与按钮同一套 token；移动端字号由 base.css 抬到 16px。
-->
<script setup>
import { computed } from 'vue'

const props = defineProps({
  modelValue: { type: [String, Number], default: '' },
  label: { type: String, default: '' },
  type: { type: String, default: 'text' },
  placeholder: { type: String, default: '' },
  autocomplete: { type: String, default: 'off' },
  options: { type: Array, default: () => [] }, // [{value,label}] → 渲染 select
  size: { type: String, default: 'md' },
  error: { type: String, default: '' },
  hint: { type: String, default: '' },
  disabled: { type: Boolean, default: false },
})

const emit = defineEmits(['update:modelValue', 'enter'])
const isSelect = computed(() => props.type === 'select')
const value = computed({
  get: () => props.modelValue,
  set: (v) => emit('update:modelValue', v),
})
</script>

<template>
  <label class="field" :class="[`field--${size}`, { 'field--error': error }]">
    <span v-if="label" class="field__label">{{ label }}</span>
    <select v-if="isSelect" v-model="value" :disabled="disabled" :aria-invalid="!!error">
      <option v-for="o in options" :key="o.value" :value="o.value">{{ o.label }}</option>
    </select>
    <input
      v-else
      v-model="value"
      :type="type"
      :placeholder="placeholder"
      :autocomplete="autocomplete"
      :disabled="disabled"
      :aria-invalid="!!error"
      @keydown.enter="emit('enter')"
    />
    <span v-if="error" class="field__error">{{ error }}</span>
    <span v-else-if="hint" class="field__hint">{{ hint }}</span>
  </label>
</template>

<style scoped>
.field {
  display: flex;
  flex-direction: column;
  gap: 6px;
  min-width: 0;
  font-size: 12.5px;
  color: var(--muted);
}
.field__label {
  font-weight: 600;
  color: var(--text);
}
.field input,
.field select {
  width: 100%;
  height: 40px;
  padding: 0 12px;
  border: 1px solid var(--line-strong);
  border-radius: 9px;
  font: inherit;
  font-size: 13.5px;
  color: var(--text);
  background: #fff;
  transition:
    border-color 150ms var(--ease-out),
    box-shadow 150ms var(--ease-out);
}
.field--sm input,
.field--sm select {
  height: 34px;
  padding: 0 10px;
  font-size: 13px;
}
.field input::placeholder,
.field select::placeholder {
  color: var(--muted);
}
.field input:focus,
.field select:focus {
  outline: none;
  border-color: var(--primary);
  box-shadow: var(--focus-ring);
}
.field--error input,
.field--error select {
  border-color: var(--err);
}
.field__error {
  color: var(--err-text);
  font-size: 12px;
  line-height: 1.45;
}
.field__hint {
  color: var(--muted);
  font-size: 12px;
  line-height: 1.45;
}
@media (pointer: coarse) {
  .field input,
  .field select,
  .field--sm input,
  .field--sm select {
    height: 44px;
  }
}
</style>