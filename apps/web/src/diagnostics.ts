import { noemaApi } from "./api";
import type { AppState } from "./store";
import { errorMessage } from "./ui";

export async function exportDiagnostics(
  state: AppState,
  onOk: (msg: string) => void,
  onErr: (msg: string) => void,
): Promise<void> {
  try {
    const serverDiag = await noemaApi.diagnostics();
    const payload = {
      ...serverDiag,
      client: {
        url: window.location.href,
        user_agent: navigator.userAgent,
        ws_connected: state.wsConnected,
        errors: state.clientErrors.slice(-30),
        refresh_warnings: state.refreshWarnings,
      },
    };
    const json = JSON.stringify(payload, null, 2);
    if (navigator.clipboard?.writeText) {
      await navigator.clipboard.writeText(json).catch(() => {});
    }
    const blob = new Blob([json], { type: "application/json;charset=utf-8" });
    const url = URL.createObjectURL(blob);
    const a = document.createElement("a");
    a.href = url;
    a.download = `noema-diagnostics-${serverDiag.version}.json`;
    a.click();
    window.setTimeout(() => URL.revokeObjectURL(url), 1000);
    onOk("诊断信息已导出（已脱敏，不含密钥）");
  } catch (err) {
    onErr(errorMessage(err));
  }
}
