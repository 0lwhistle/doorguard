<!--
  LogsView.vue — 门禁记录查询（筛选 + 分页）

  查询条件、分页游标都是本页局部状态（不放进全局 store：离开页面即丢弃，
  符合"筛选是页面的事"）；请求经 api/logs，错误统一走 toast。
  只做接口支持的过滤：时间范围、用户 ID、每页条数。
-->
<script setup>
import { computed, onMounted, reactive, ref } from 'vue'
import AppButton from '../components/AppButton.vue'
import AppCard from '../components/AppCard.vue'
import AppField from '../components/AppField.vue'
import AppPager from '../components/AppPager.vue'
import DataTable from '../components/DataTable.vue'
import StatusPill from '../components/StatusPill.vue'
import { DEFAULT_PAGE_SIZE, PAGE_SIZES, queryLogs } from '../api/logs'
import { dateStr, daysAgo, isPass } from '../utils/format'
import { toast } from '../stores/toast'

const COLUMNS = [
  { key: 'time', label: '时间', width: '20%' },
  { key: 'user', label: '用户' },
  { key: 'method_name', label: '方式', width: '13%' },
  { key: 'result', label: '结果', width: '12%' },
]

const filters = reactive({
  from: '',
  to: '',
  userId: '',
  pageSize: DEFAULT_PAGE_SIZE,
})
const pageSizeOptions = PAGE_SIZES.map((n) => ({ value: n, label: String(n) }))

const rows = ref([])
const loading = ref(false)
const page = ref(1)
const pages = ref(1)
const total = ref(0)
const preset = ref('')

const rangeText = computed(() => (filters.from || filters.to ? `${filters.from || '…'} ~ ${filters.to || '…'}` : '全部时间'))

function applyPreset(name) {
  preset.value = name
  const today = new Date()
  if (name === 'today') {
    filters.from = dateStr(today)
    filters.to = dateStr(today)
  } else if (name === '7d') {
    filters.from = daysAgo(6, today)
    filters.to = dateStr(today)
  } else {
    filters.from = ''
    filters.to = ''
  }
  load(1)
}

async function load(next = page.value) {
  loading.value = true
  try {
    const res = await queryLogs({
      from: filters.from,
      to: filters.to,
      userId: filters.userId.trim(),
      page: next,
      pageSize: filters.pageSize,
    })
    rows.value = res.logs || []
    page.value = res.page || 1
    pages.value = res.pages || 1
    total.value = res.total || 0
  } catch (err) {
    rows.value = []
    toast.err(err.message)
  } finally {
    loading.value = false
  }
}

onMounted(() => load(1))
</script>

<template>
  <div class="logs">
    <div class="page-head">
      <div>
        <h1 class="page-title">门禁记录查询</h1>
        <p class="page-sub">当前范围：{{ rangeText }}</p>
      </div>
      <div class="page-actions">
        <span class="mobile-hint muted small">表格可左右滑动</span>
        <AppButton variant="ghost" size="sm" icon="refresh" :loading="loading" @click="load(page)">刷新</AppButton>
      </div>
    </div>

    <AppCard>
      <div class="filters">
        <AppField v-model="filters.from" label="开始" type="date" size="sm" />
        <AppField v-model="filters.to" label="结束" type="date" size="sm" />
        <AppField v-model="filters.userId" label="用户 ID" size="sm" placeholder="可留空" @enter="load(1)" />
        <AppField v-model="filters.pageSize" label="每页" type="select" size="sm" :options="pageSizeOptions" />
        <div class="quick">
          <button
            v-for="p in [
              { key: 'today', label: '今天' },
              { key: '7d', label: '近 7 天' },
              { key: 'all', label: '全部' },
            ]"
            :key="p.key"
            class="chip"
            :class="{ 'chip--on': preset === p.key }"
            type="button"
            @click="applyPreset(p.key)"
          >
            {{ p.label }}
          </button>
        </div>
        <AppButton icon="search" :loading="loading" @click="load(1)">查询</AppButton>
      </div>

      <DataTable
        bare
        :columns="COLUMNS"
        :rows="rows"
        :loading="loading"
        row-key="ts"
        :empty-text="loading ? '查询中…' : '该条件下没有记录'"
      >
        <template #cell-time="{ row }">
          <span class="mono nowrap">{{ row.time }}</span>
        </template>
        <template #cell-user="{ row }">
          <div v-if="row.user_name || row.user_id" class="cell-user">
            <span class="avatar" aria-hidden="true">{{ (row.user_name || '?').slice(0, 1) }}</span>
            <div class="cell-user__txt">
              <div class="cell-user__name" :title="row.user_name">{{ row.user_name || '—' }}</div>
              <div class="cell-user__id mono">{{ row.user_id ? `ID ${row.user_id}` : '无用户' }}</div>
            </div>
          </div>
          <span v-else class="muted">未知</span>
        </template>
        <template #cell-result="{ row }">
          <StatusPill :kind="isPass(row.result) ? 'pass' : 'deny'" :label="isPass(row.result) ? '通过' : '拒绝'" />
        </template>
      </DataTable>

      <AppPager :page="page" :pages="pages" :total="total" @change="load" />
    </AppCard>
  </div>
</template>

<style scoped>
.logs {
  display: flex;
  flex-direction: column;
  gap: 16px;
}
.page-head {
  display: flex;
  align-items: flex-end;
  justify-content: space-between;
  gap: 16px;
}
.page-title {
  font-size: 24px;
  line-height: 1.2;
  font-weight: 650;
  letter-spacing: -0.02em;
}
.page-sub {
  margin-top: 5px;
  font-size: 13px;
  color: var(--muted);
}
.page-actions {
  display: flex;
  align-items: center;
  gap: 8px;
  flex: none;
}
.mobile-hint {
  display: none;
}
.nowrap {
  white-space: nowrap;
}
.filters {
  display: flex;
  flex-wrap: wrap;
  align-items: flex-end;
  gap: 10px;
  padding-bottom: 14px;
  margin-bottom: 2px;
  border-bottom: 1px solid var(--line);
}
.filters :deep(.field) {
  min-width: 130px;
}
.quick {
  display: flex;
  gap: 6px;
  padding-bottom: 1px;
}
.chip {
  height: 34px;
  padding: 0 12px;
  border: 1px solid var(--line);
  border-radius: var(--radius-pill);
  background: #fff;
  color: var(--muted);
  font: inherit;
  font-size: 12.5px;
  cursor: pointer;
  transition:
    background 150ms var(--ease-out),
    border-color 150ms var(--ease-out),
    color 150ms var(--ease-out);
}
@media (hover: hover) and (pointer: fine) {
  .chip:hover {
    border-color: var(--primary);
    color: var(--primary-deep);
    background: var(--primary-light);
  }
}
.chip--on,
.chip--on:hover {
  border-color: var(--primary);
  background: var(--primary);
  color: #fff;
  font-weight: 600;
}
@media (pointer: coarse) {
  .chip {
    height: 44px;
  }
}
.cell-user {
  display: flex;
  align-items: center;
  gap: 9px;
  min-width: 0;
}
.avatar {
  width: 30px;
  height: 30px;
  flex: none;
  border-radius: 50%;
  display: grid;
  place-items: center;
  background: var(--primary-light);
  color: var(--primary-deep);
  font-size: 11.5px;
  font-weight: 650;
}
.cell-user__txt {
  min-width: 0;
}
.cell-user__name {
  font-weight: 600;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
  max-width: 200px;
}
.cell-user__id {
  margin-top: 1px;
  font-size: 11px;
  color: var(--muted);
}
@media (max-width: 700px) {
  .page-head {
    align-items: flex-start;
    flex-direction: column;
  }
  .filters :deep(.field) {
    flex: 1;
    min-width: 120px;
  }
  .mobile-hint {
    display: inline;
  }
}
</style>