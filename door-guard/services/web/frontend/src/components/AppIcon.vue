<!--
  AppIcon.vue — 内联 SVG 图标集

  为什么不用图标字体/CDN：设备可能在无外网的局域网里，任何外部资源都会 404；
  内联路径也是最省字节的做法。新增图标在 ICONS 里加一条即可。
-->
<script setup>
import { computed } from 'vue'

const props = defineProps({
  name: { type: String, required: true },
  size: { type: [Number, String], default: 18 },
})

const ICONS = {
  door: 'M6 3h9a2 2 0 0 1 2 2v14H6zM15 12h.01',
  gauge: 'M12 14a2 2 0 1 0 0-4 2 2 0 0 0 0 4zM13.5 10.5 19 5M4 20a9 9 0 1 1 16 0',
  list: 'M8 6h13M8 12h13M8 18h13M3 6h.01M3 12h.01M3 18h.01',
  key: 'M15 7a4 4 0 1 0-3.9 5H10l-1 1v2H7l-1 1v2H4v-3l7-7',
  upload: 'M12 16V4m0 0L8 8m4-4 4 4M4 20h16',
  video: 'M3 7a2 2 0 0 1 2-2h9a2 2 0 0 1 2 2v10a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2zM16 10l5-3v10l-5-3',
  logout: 'M15 12H3m0 0 4-4m-4 4 4 4M13 4h5a2 2 0 0 1 2 2v12a2 2 0 0 1-2 2h-5',
  refresh: 'M20 12a8 8 0 1 1-2.3-5.7M20 4v4h-4',
  close: 'M6 6l12 12M18 6 6 18',
  warn: 'M12 3 2 20h20zM12 9v5m0 3h.01',
  alert: 'M12 4 3.5 19h17L12 4ZM12 9v4.5M12 17h.01',
  check: 'M4 13l5 5L20 7',
  left: 'M15 5l-7 7 7 7',
  right: 'M9 5l7 7-7 7',
  chev: 'M9 5l7 7-7 7',
  'chev-down': 'M5 9l7 7 7-7',
  clock: 'M12 7v5l3 2M21 12a9 9 0 1 1-18 0 9 9 0 0 1 18 0z',
  user: 'M4 20a8 8 0 0 1 16 0M12 4a4 4 0 1 1 0 8 4 4 0 0 1 0-8z',
  users: 'M17 21v-2a4 4 0 0 0-4-4H5a4 4 0 0 0-4 4v2M9 11a4 4 0 1 0 0-8 4 4 0 0 0 0 8zM23 21v-2a4 4 0 0 0-3-3.87M16 3.13a4 4 0 0 1 0 7.75',
  sliders: 'M4 21v-7M4 10V3M12 21v-9M12 8V3M20 21v-5M20 12V3M1 14h6M9 8h6M17 16h6',
  lock: 'M6 11h12v9H6zM9 11V8a3 3 0 0 1 6 0v3',
  chip: 'M8 8h8v8H8zM4 9V6a2 2 0 0 1 2-2h3M20 15v3a2 2 0 0 1-2 2h-3M20 9V6a2 2 0 0 0-2-2h-3M4 15v3a2 2 0 0 0 2 2h3',
  search: 'M11 19a8 8 0 1 0 0-16 8 8 0 0 0 0 16zM21 21l-4.3-4.3',
  heart: 'M12 20s-7-4.3-7-9a4 4 0 0 1 7-2.6A4 4 0 0 1 19 11c0 4.7-7 9-7 9z',
  plus: 'M12 5v14M5 12h14',
  edit: 'M4 20h4L18.5 9.5a2.1 2.1 0 0 0-3-3L5 17v3zM13.5 7.5l3 3',
  trash: 'M4 7h16M9 7V4.5h6V7M6.5 7l.8 12.2A2 2 0 0 0 9.3 21h5.4a2 2 0 0 0 2-1.8L17.5 7M10 11v6M14 11v6',
  filter: 'M4 6h16M7 12h10M10 18h4',
  shield: 'M12 3 5 6v5.5c0 4.4 3 7.6 7 9.5 4-1.9 7-5.1 7-9.5V6l-7-3ZM9 12l2 2 4-4',
  globe: 'M12 3.5a8.5 8.5 0 1 0 0 17 8.5 8.5 0 0 0 0-17ZM3.5 12h17M12 3.5c2.2 2.4 3.4 5.2 3.4 8.5S14.2 18.1 12 20.5c-2.2-2.4-3.4-5.2-3.4-8.5S9.8 5.9 12 3.5Z',
  power: 'M12 3v8M7.1 6.3a8 8 0 1 0 9.8 0',
  download: 'M12 4v11m0 0 4.5-4.5M12 15l-4.5-4.5M4.5 19.5h15',
  wifi: 'M3 9a14 14 0 0 1 18 0M6.5 12.5a9 9 0 0 1 11 0M10 16a4 4 0 0 1 4 0M12 19h.01',
  camera: 'M4 8.5h3l1.5-2h7l1.5 2h3A1.5 1.5 0 0 1 21.5 10v8A1.5 1.5 0 0 1 20 19.5H4A1.5 1.5 0 0 1 2.5 18v-8A1.5 1.5 0 0 1 4 8.5ZM12 10a3.5 3.5 0 1 0 0 7 3.5 3.5 0 0 0 0-7Z',
  finger: 'M12 3.5c-4.5 0-7.5 3.2-7.5 7.6 0 2.2.6 4.2 1.6 6M12 7c-2.4 0-4 1.6-4 4.2 0 2 .5 3.8 1.5 5.3M12 10.5c-.7 0-1.2.5-1.2 1.3 0 2.3.5 4.4 1.5 6.2M15.6 7.5c1.7.8 2.9 2.4 2.9 4.7 0 2.4-.4 4.6-1.2 6.3M18.8 5.4c1.5 1.3 2.2 3.2 2.2 5.6 0 1.7-.1 3.2-.4 4.6',
  eye: 'M2.5 12S6 6.5 12 6.5 21.5 12 21.5 12 18 17.5 12 17.5 2.5 12 2.5 12ZM12 15a3 3 0 1 0 0-6 3 3 0 0 0 0 6Z',
}

const path = computed(() => ICONS[props.name] || ICONS.door)
</script>

<template>
  <svg
    :width="size"
    :height="size"
    viewBox="0 0 24 24"
    fill="none"
    stroke="currentColor"
    stroke-width="1.8"
    stroke-linecap="round"
    stroke-linejoin="round"
    aria-hidden="true"
  >
    <path :d="path" />
  </svg>
</template>