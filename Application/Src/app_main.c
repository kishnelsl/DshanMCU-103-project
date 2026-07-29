#include "app_main.h"

#include "FreeRTOS.h"

#include "app_config.h"
#include "app_resources.h"
#include "app_tasks.h"

/**
 * @brief 初始化应用层资源并创建全部应用任务。
 * @note 任一步骤失败都会触发configASSERT并停止继续运行。
 */
void App_Main(void)
{
    AppUiModel_t initial_ui = {0};                 /* 系统启动时显示的初始UI模型。 */
    AppIndicatorCmd_t initial_indicator = {0};     /* 系统启动时执行的初始灯效命令。 */

    /* 先创建任务通信需要的队列和互斥锁。 */
    configASSERT(AppResources_Init() == APP_STATUS_OK);

    /* 初始页面表示系统正常、处于撤防状态且Flash可用。 */
    initial_ui.state = APP_STATE_DISARMED;
    initial_ui.page = APP_UI_PAGE_HOME;
    initial_ui.armed = 0U;
    initial_ui.storage_ok = 1U;
    configASSERT(xQueueOverwrite(g_uiQueue, &initial_ui) == pdPASS);

    /* 初始绿色常亮表示系统已经正常启动。 */
    initial_indicator.primary_rgb = APP_RGB_GREEN;
    initial_indicator.pattern = APP_INDICATOR_SOLID;
    configASSERT(xQueueOverwrite(g_indicatorQueue, &initial_indicator) == pdPASS);

    /* 资源准备完成后再创建六个应用任务。 */
    configASSERT(AppTasks_Create() == APP_STATUS_OK);
}
