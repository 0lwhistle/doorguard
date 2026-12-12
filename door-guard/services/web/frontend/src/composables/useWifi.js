/*
 * useWifi.js — WiFi 面板的状态与动作（NetworkCard 的组合式逻辑）
 *
 * 为什么抽出来：components/ 的纪律是不直接 import api/（frontend_check.py
 * 可执行检查）。NetworkCard 只负责渲染，WiFi 的取数/扫描/加入/删除放在这里，
 * 由视图层组件调用；仍是组件实例级状态，不引入全局 store。
 */
import { reactive, ref } from 'vue'
import { getWifi, joinWifi, removeWifi, scanWifi } from '../api/network'

export function useWifi() {
  const wifi = reactive({ status: null, networks: [], scan: [], scanning: false })
  const joinForm = reactive({ ssid: '', psk: '' })   /* 点扫描项/手动添加的加入表单 */
  const wifiErr = ref('')

  async function loadWifi() {
    try {
      const w = await getWifi()
      wifi.status = w.status || null
      wifi.networks = w.networks || []
      wifi.scan = w.scan || []
    } catch {
      /* 加载失败保持旧值；下次刷新覆盖 */
    }
  }

  async function onScan() {
    wifiErr.value = ''
    try {
      await scanWifi()
    } catch { /* 202 外的失败忽略，定时拉取兜底 */ }
    wifi.scanning = true
    const poll = () => loadWifi()
    setTimeout(poll, 4000)
    setTimeout(poll, 8000)
    setTimeout(poll, 12000)
    setTimeout(() => { wifi.scanning = false }, 13000)
  }

  function pickScan(item) {
    wifiErr.value = ''
    joinForm.ssid = item.ssid
    joinForm.psk = ''
  }

  function pickManual() {
    wifiErr.value = ''
    joinForm.ssid = ''
    joinForm.psk = ''
  }

  async function applyJoin() {
    wifiErr.value = ''
    try {
      await joinWifi(joinForm.ssid, joinForm.psk)
      joinForm.ssid = ''
      joinForm.psk = ''
      await loadWifi()
    } catch (e) {
      wifiErr.value = e?.message || '加入失败'
    }
  }

  async function onRemove(ssid) {
    wifiErr.value = ''
    try {
      await removeWifi(ssid)
      await loadWifi()
    } catch (e) {
      wifiErr.value = e?.message || '删除失败'
    }
  }

  function isSaved(ssid) {
    return wifi.networks.some((n) => n.ssid === ssid)
  }

  return {
    wifi,
    joinForm,
    wifiErr,
    loadWifi,
    onScan,
    pickScan,
    pickManual,
    applyJoin,
    onRemove,
    isSaved,
  }
}