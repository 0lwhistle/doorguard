<!--
  NetworkCard.vue — 网络配置卡片（纯展示）

  入参 info = /api/network 快照，pending = 应用进行中；组件不认识接口与
  store，应用动作原样 emit 给视图层（分层纪律：components 不碰 api/store）。
  未拿到地址的项服务端已统一给 0.0.0.0，这里只做视觉上的降权显示。

  点号固定输入（2026-09-28，与设备端 net_set 同交互）：地址框只敲数字，
  每 3 位自动插点号；完整度门禁 = 恰 12 位数字；提交前规范化去段内前导零
  （设备侧解析拒 "001" 形态）。规则实现在 utils/format.js（纯函数，可单测）。
-->
<script setup>
import { computed, reactive, watch } from 'vue'
import AppButton from './AppButton.vue'
import { useWifi } from '../composables/useWifi'
import { ipv4Autodot, ipv4Complete, ipv4Normalize, ipv4Octets, ipv4Pad } from '../utils/format'

const props = defineProps({
  info: { type: Object, default: null },
  pending: { type: Boolean, default: false },
})
const emit = defineEmits(['apply', 'refresh'])

const form = reactive({ mode: 'dhcp', net_if: 'auto', ip: '', netmask: '', gateway: '' })
const touched = reactive({ ip: false, netmask: false, gateway: false })
let edited = false                /* 用户动过表单后,轮询回填不得再覆盖输入 */

/* 有快照且用户还没动过表单时,用设备当前值回填(首次进页/切设备)。
 * 回填走补零形态(与设备端弹窗预填一致,否则 12 位门禁会拦住"没动过
 * 就应用");"0.0.0.0" = 未配置/未取址,视作空 */
watch(
  () => props.info,
  (n) => {
    if (!n || edited) return
    form.mode = n.mode === 'static' ? 'static' : 'dhcp'
    form.net_if = n.net_if || 'auto'
    const conf = n.configured || {}
    const pick = (v) => (v && v !== '0.0.0.0' ? v : '')
    form.ip = ipv4Pad(pick(conf.ip) || (n.have_ip ? pick(n.ip) : ''))
    form.netmask = ipv4Pad(pick(conf.netmask) || (n.have_ip ? pick(n.netmask) : ''))
    form.gateway = ipv4Pad(pick(conf.gateway) || (n.have_ip ? pick(n.gateway) : ''))
  },
  { immediate: true },
)

/* 输入即格式化:抽数字按 3 位一组重插点号(用户敲的点号也会被剥掉重排) */
function onAddrInput(key) {
  edited = true
  form[key] = ipv4Autodot(form[key])
}

const isStatic = computed(() => form.mode === 'static')



function validIp(v) {
  const a = ipv4Octets(v)
  if (!a) return false
  if (a[0] === 0 || a[0] === 127 || (a[0] === 169 && a[1] === 254)) return false
  return !(a[0] === 0 && a[1] === 0 && a[2] === 0 && a[3] === 0)
}
function validMask(v) {
  const a = ipv4Octets(v)
  if (!a) return false
  /* 连续掩码:n 加最低置位位回绕到 2^32(与设备端 mask_continuous 同款)。
   * JS 位运算是 int32——旧写法 (n|(n+1))>>>0===0xffffffff 除 /31 外全拒
   * (255.255.255.0 也拒,潜伏 bug,2026-09-28 修复) */
  const n = ((a[0] << 24) | (a[1] << 16) | (a[2] << 8) | a[3]) >>> 0
  if (n === 0) return false
  return n + (n & -n) === 0x100000000
}

const errors = computed(() => {
  const e = {}
  if (!isStatic.value) return e
  const hint = '请输满 12 位数字,点号自动补全'
  if (touched.ip && !ipv4Complete(form.ip)) e.ip = hint
  else if (touched.ip && !validIp(form.ip)) e.ip = 'IP 不合法(不能是 0/环回/链路本地)'
  if (touched.netmask && !ipv4Complete(form.netmask)) e.netmask = hint
  else if (touched.netmask && !validMask(form.netmask)) e.netmask = '掩码不合法(须为连续掩码)'
  if (touched.gateway && form.gateway !== '' && !ipv4Complete(form.gateway)) e.gateway = hint
  else if (touched.gateway && form.gateway !== '' && !ipv4Octets(form.gateway))
    e.gateway = '网关格式不合法(可留空 = 不设网关)'
  return e
})

const canApply = computed(() => {
  if (!isStatic.value) return true
  return (
    ipv4Complete(form.ip) &&
    validIp(form.ip) &&
    ipv4Complete(form.netmask) &&
    validMask(form.netmask) &&
    (form.gateway === '' || (ipv4Complete(form.gateway) && ipv4Octets(form.gateway)))
  )
})

function markTouched() {
  edited = true
  touched.ip = touched.netmask = touched.gateway = true
}

/* 提交载荷:规范化去段内前导零("192.168.001.010"→"192.168.1.10") */
function applyPayload() {
  return {
    mode: form.mode,
    net_if: form.net_if,
    ip: ipv4Normalize(form.ip),
    netmask: ipv4Normalize(form.netmask),
    gateway: form.gateway === '' ? '' : ipv4Normalize(form.gateway),
  }
}

/* ---- WiFi 管理(net_if=wifi 时展开;psk 不回传,存删只按 ssid) ---- */
const {
  wifi, joinForm, wifiErr, loadWifi, onScan, pickScan, pickManual, applyJoin, onRemove, isSaved,
} = useWifi()

watch(
  () => props.info,
  (n) => {
    /* wifi 与 auto 都显示 WiFi 面板,二者都要加载数据(2026-12-12) */
    if (n && n.net_if !== 'eth')
      loadWifi()
  },
)
/* 用户在表单里刚切到 WiFi/自动时,props.info 仍是上次保存的族——立即拉
 * 一次,否则面板会空着显示“未连接/无已存网络”直到手动扫描 */
watch(
  () => form.net_if,
  (v) => {
    if (v !== 'eth')
      loadWifi()
  },
)

defineExpose({ markTouched, form, canApply })
</script>

<template>
  <div class="net">
    <p class="muted small" v-if="!info">加载中…</p>
    <template v-else>
      <div class="rows">
        <div class="row"><span class="k">接口</span><span class="v mono">{{ info.ifname || '—' }}</span></div>
        <div class="row">
          <span class="k">IP 地址</span>
          <span class="v mono" :class="{ zero: !info.have_ip }">{{ info.ip }}</span>
        </div>
        <div class="row">
          <span class="k">子网掩码</span>
          <span class="v mono" :class="{ zero: !info.have_ip }">{{ info.netmask }}</span>
        </div>
        <div class="row">
          <span class="k">默认网关</span>
          <span class="v mono" :class="{ zero: !info.have_ip }">{{ info.gateway }}</span>
        </div>
        <div class="row">
          <span class="k">状态</span>
          <span class="v" :class="info.online ? 'ok' : 'bad'">{{ info.online ? '已联网' : '未联网' }}</span>
        </div>
      </div>

      <div class="section-label">地址模式</div>
      <div class="mode">
        <label :class="{ active: form.mode === 'dhcp' }">
          <input type="radio" value="dhcp" v-model="form.mode" /> DHCP 自动获取
        </label>
        <label :class="{ active: form.mode === 'static' }">
          <input type="radio" value="static" v-model="form.mode" /> 静态地址
        </label>
      </div>

      <!-- 网卡族选择(2026-12-12):配置目标显式化,从源头避免多网卡选口冲突 -->
      <div class="mode">
        <label :class="{ active: form.net_if === 'eth' }">
          <input type="radio" value="eth" v-model="form.net_if" /> 有线网口
        </label>
        <label :class="{ active: form.net_if === 'wifi' }">
          <input type="radio" value="wifi" v-model="form.net_if" /> WiFi
        </label>
        <label :class="{ active: form.net_if === 'auto' }">
          <input type="radio" value="auto" v-model="form.net_if" /> 自动
        </label>
      </div>

      <!-- WiFi 管理(选 WiFi/自动时展开):状态/已存(可删)/扫描结果(点按加入) -->
      <div v-if="form.net_if !== 'eth'" class="wifi">
        <div class="wrow">
          <span class="k">当前</span>
          <span class="mono">{{ wifi.status?.ssid || '未连接' }}</span>
        </div>
        <div class="wactions">
          <AppButton size="sm" :loading="wifi.scanning" @click="onScan">扫描</AppButton>
          <AppButton size="sm" variant="ghost" @click="pickManual">手动添加</AppButton>
        </div>
        <div class="saved">
          <span class="k">已存({{ wifi.networks.length }}/8):</span>
          <span v-for="n in wifi.networks" :key="n.ssid" class="chip">
            {{ n.ssid }}
            <a class="del" @click.prevent="onRemove(n.ssid)">删除</a>
          </span>
          <span v-if="!wifi.networks.length" class="k">无</span>
        </div>
        <div v-if="joinForm.ssid !== ''" class="joinbox">
          <div class="wrow"><span class="k">加入</span><span class="mono">{{ joinForm.ssid }}</span></div>
          <input v-model.trim="joinForm.psk" placeholder="密码(开放网络留空)" />
          <AppButton size="sm" @click="applyJoin">连接</AppButton>
        </div>
        <div v-if="wifiErr" class="werr">{{ wifiErr }}</div>
        <div class="scanlist">
          <button v-for="(s, i) in wifi.scan" :key="s.ssid + i" class="sitem"
            :class="{ saved: isSaved(s.ssid) }" @click="pickScan(s)">
            <span class="mono">{{ s.ssid }}</span>
            <span class="sig">{{ s.locked ? '加密' : '开放' }} {{ s.signal }} dBm</span>
          </button>
          <p v-if="!wifi.scan.length" class="muted small">暂无扫描结果,请点扫描</p>
        </div>
      </div>

      <div v-if="isStatic" class="fields">
        <label>
          <span>IP 地址</span>
          <input v-model.trim="form.ip" @input="onAddrInput('ip')" @blur="touched.ip = true"
            placeholder="只输数字,如 192168001050" inputmode="numeric"
            :class="{ err: errors.ip }" />
          <em v-if="errors.ip">{{ errors.ip }}</em>
        </label>
        <label>
          <span>子网掩码</span>
          <input v-model.trim="form.netmask" @input="onAddrInput('netmask')"
            @blur="touched.netmask = true" placeholder="只输数字,如 255255255000" inputmode="numeric"
            :class="{ err: errors.netmask }" />
          <em v-if="errors.netmask">{{ errors.netmask }}</em>
        </label>
        <label>
          <span>默认网关</span>
          <input v-model.trim="form.gateway" @input="onAddrInput('gateway')"
            @blur="touched.gateway = true" placeholder="只输数字,可留空" inputmode="numeric"
            :class="{ err: errors.gateway }" />
          <em v-if="errors.gateway">{{ errors.gateway }}</em>
        </label>
      </div>

      <p class="muted small note">
        地址只输数字,点号自动补全(12 位 = 四段);应用静态地址后,请用<b>新地址</b>重新访问本页;配置会持久化,重启后自动恢复。
      </p>
      <div class="actions">
        <AppButton :disabled="!canApply" :loading="pending" @click="markTouched(); emit('apply', applyPayload())">
          应用配置
        </AppButton>
        <AppButton variant="ghost" size="sm" icon="refresh" @click="emit('refresh')">刷新</AppButton>
      </div>
    </template>
  </div>
</template>

<style scoped>
.net {
  display: flex;
  flex-direction: column;
  min-width: 0;
}
.rows {
  display: flex;
  flex-direction: column;
  margin-bottom: 16px;
}
.row {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 12px;
  padding: 9px 0;
  border-bottom: 1px dashed var(--line);
  font-size: 13px;
}
.row:last-child {
  border-bottom: 0;
}
.k {
  color: var(--muted);
}
.v {
  text-align: right;
  overflow-wrap: anywhere;
}
.mono {
  font-variant-numeric: tabular-nums;
}
.zero {
  color: var(--muted);
}
.ok {
  color: var(--ok-text);
  font-weight: 600;
}
.bad {
  color: var(--err-text);
  font-weight: 600;
}
.section-label {
  margin: 2px 0 7px;
  font-size: 11px;
  font-weight: 650;
  letter-spacing: 0.05em;
  text-transform: uppercase;
  color: var(--muted);
}
.mode {
  display: flex;
  gap: 8px;
  margin-bottom: 12px;
  flex-wrap: wrap;
}
.mode label {
  flex: 1;
  min-width: 110px;
  display: flex;
  align-items: center;
  gap: 7px;
  padding: 9px 11px;
  border: 1px solid var(--line);
  border-radius: 9px;
  cursor: pointer;
  font-size: 13px;
  color: var(--muted);
  background: #fff;
  transition:
    border-color 150ms var(--ease-out),
    background 150ms var(--ease-out),
    color 150ms var(--ease-out);
}
.mode label input {
  accent-color: var(--primary);
  flex: none;
}
.mode label.active {
  border-color: var(--primary);
  background: var(--primary-light);
  color: var(--primary-deep);
  font-weight: 600;
}
.mode label:focus-within {
  box-shadow: var(--focus-ring);
}
.fields {
  display: grid;
  gap: 10px;
  margin-bottom: 10px;
}
.fields label {
  display: grid;
  gap: 5px;
  font-size: 12.5px;
  color: var(--text);
}
.fields input {
  height: 38px;
  padding: 0 11px;
  border: 1px solid var(--line-strong);
  border-radius: 9px;
  font-family: inherit;
  font-variant-numeric: tabular-nums;
  background: #fff;
  transition:
    border-color 150ms var(--ease-out),
    box-shadow 150ms var(--ease-out);
}
.fields input:focus {
  outline: none;
  border-color: var(--primary);
  box-shadow: var(--focus-ring);
}
.fields input.err {
  border-color: var(--err);
}
.fields em {
  color: var(--err-text);
  font-style: normal;
  font-size: 12px;
  line-height: 1.45;
}
.note {
  margin: 2px 0 12px;
}
.actions {
  display: flex;
  gap: 8px;
  align-items: center;
  flex-wrap: wrap;
}
.wifi {
  border: 1px solid var(--line);
  border-radius: 12px;
  padding: 12px;
  margin-bottom: 12px;
  background: var(--surface-2);
}
.wrow {
  display: flex;
  justify-content: space-between;
  gap: 12px;
  font-size: 13px;
  margin-bottom: 8px;
}
.wactions {
  display: flex;
  gap: 8px;
  margin-bottom: 10px;
}
.saved {
  font-size: 12.5px;
  margin-bottom: 8px;
  display: flex;
  flex-wrap: wrap;
  gap: 6px;
  align-items: center;
}
.chip {
  display: inline-flex;
  align-items: center;
  gap: 5px;
  padding: 3px 9px;
  border: 1px solid var(--line);
  border-radius: var(--radius-pill);
  background: #fff;
}
.chip .del {
  cursor: pointer;
  color: var(--err-text);
  font-weight: 600;
}
.joinbox {
  display: grid;
  gap: 7px;
  margin-bottom: 10px;
}
.joinbox input {
  height: 36px;
  padding: 0 10px;
  border: 1px solid var(--line-strong);
  border-radius: 8px;
  background: #fff;
}
.joinbox input:focus {
  outline: none;
  border-color: var(--primary);
  box-shadow: var(--focus-ring);
}
.werr {
  color: var(--err-text);
  font-size: 12px;
  margin-bottom: 6px;
}
.scanlist {
  display: grid;
  gap: 6px;
  max-height: 240px;
  overflow: auto;
}
.sitem {
  display: flex;
  justify-content: space-between;
  align-items: center;
  gap: 10px;
  padding: 8px 10px;
  border: 1px solid var(--line);
  border-radius: 8px;
  background: #fff;
  cursor: pointer;
  font-size: 13px;
  text-align: left;
  transition:
    border-color 150ms var(--ease-out),
    background 150ms var(--ease-out);
}
@media (hover: hover) and (pointer: fine) {
  .sitem:hover {
    border-color: var(--primary);
    background: var(--primary-light);
  }
}
.sitem.saved {
  border-color: var(--primary);
}
.sig {
  color: var(--muted);
  font-size: 12px;
  white-space: nowrap;
}
@media (pointer: coarse) {
  .mode label,
  .sitem {
    min-height: 44px;
  }
  .fields input,
  .joinbox input {
    height: 44px;
  }
}
</style>