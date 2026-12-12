<template>
  <div class="page flex flex-col bg-background">
    <header class="max-w-3xl w-full mx-auto p-5"><h1 class="text-xl font-semibold">{{ $t('settings_page.title') }}</h1></header>
    <div class="flex-1 min-h-0 overflow-y-auto pb-safe-nav">
      <div class="max-w-3xl mx-auto px-5 space-y-2">
        <div class="md3-list" v-for="entry in entries" :key="entry.path">
          <Ripple @click="$router.push(entry.path)" tabindex="0" class="md3-list-item">
            <div class="flex items-center gap-4 px-5 py-5">
              <component :is="entry.icon" class="text-primary shrink-0" />
              <div class="flex-1"><h2 class="text-sm font-medium">{{ $t(entry.title) }}</h2><p class="text-xs text-on-surface-variant mt-1">{{ $t(entry.description) }}</p></div>
              <Chevron class="text-on-surface-variant shrink-0" />
            </div>
          </Ripple>
        </div>
        <div class="md3-list">
          <Ripple @click="handleExportLog" tabindex="0" class="md3-list-item">
            <div class="flex items-center gap-4 px-5 py-5">
              <Text class="text-primary shrink-0" />
              <div class="flex-1">
                <h2 class="text-sm font-medium">{{ $t('settings_page.save_log.title') }}</h2>
                <p class="text-xs text-on-surface-variant mt-1">{{ exportMsg || $t('settings_page.save_log.description') }}</p>
              </div>
              <Chevron class="text-on-surface-variant shrink-0" />
            </div>
          </Ripple>
        </div>
        <p class="text-xs text-on-surface-variant px-4 py-4">{{ $t('pixel.supported') }}</p>
      </div>
    </div>
  </div>
</template>
<script setup>
import { ref } from 'vue'
import { useI18n } from 'vue-i18n'
import * as KernelSU from '@/helpers/KernelSU'
import Ripple from '@/components/ui/Ripple.vue'
import Chevron from '@/components/icons/ChevronRight.vue'
import Feather from '@/components/icons/Feather.vue'
import Tune from '@/components/icons/Tune.vue'
import Games from '@/components/icons/Games.vue'
import Language from '@/components/icons/Language.vue'
import Text from '@/components/icons/Text.vue'
const { t } = useI18n()
const exportMsg = ref('')
const exporting = ref(false)
async function handleExportLog() {
  if (exporting.value) return
  exporting.value = true
  exportMsg.value = t('settings_page.save_log.exporting')
  try {
    const path = await KernelSU.exportDiagnostics()
    exportMsg.value = t('toast.success_save_log', { path })
  } catch (e) {
    exportMsg.value = t('toast.failed_save_log') + ' ' + e.message
  } finally {
    exporting.value = false
  }
}
const entries=[
  {path:'/settings/thermal',title:'pixel.thermal_profile',description:'pixel.thermal_profile_desc',icon:Tune},
  {path:'/settings/high_fps',title:'pixel.high_fps',description:'pixel.high_fps_desc',icon:Games},
  {path:'/settings/lite_mode',title:'pixel.lite',description:'pixel.lite_desc',icon:Feather},
  {path:'/settings/disable_tweaks',title:'pixel.disabled',description:'pixel.disabled_desc',icon:Tune},
  {path:'/settings/fas',title:'pixel.fas',description:'pixel.fas_desc',icon:Tune},
  {path:'/settings/fas-advisor',title:'pixel.fas_rs_advisor',description:'pixel.fas_rs_advisor_desc',icon:Tune},
  {path:'/settings/thread-escort',title:'pixel.thread_escort',description:'pixel.thread_escort_desc',icon:Tune},
  {path:'/settings/uclamp-cap',title:'pixel.uclamp_cap',description:'pixel.uclamp_cap_desc',icon:Feather},
  {path:'/settings/language',title:'settings_page.language.title',description:'settings_page.language.description',icon:Language},
  {path:'/settings/log_level',title:'settings_page.log_level.title',description:'settings_page.log_level.description',icon:Text},
]
</script>
