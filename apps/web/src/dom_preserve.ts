export interface DomSnapshot {
  scrollY: number;
  scrollById: Record<string, number>;
  openDetails: Set<string>;
  focusId: string;
  selStart: number | null;
  selEnd: number | null;
}

function detailKey(el: HTMLDetailsElement, idx: number): string {
  if (el.dataset.detailsKey) return el.dataset.detailsKey;
  const sum = el.querySelector("summary")?.textContent?.trim() ?? "";
  return sum ? `s:${sum}` : `i:${idx}`;
}

export function captureDomSnapshot(root: HTMLElement): DomSnapshot {
  const scrollById: Record<string, number> = {};
  root.querySelectorAll<HTMLElement>(".log-scroll, .chat-box, .palette-list").forEach((el) => {
    const key = el.id || el.className;
    if (key) scrollById[key] = el.scrollTop;
  });
  const openDetails = new Set<string>();
  root.querySelectorAll<HTMLDetailsElement>("details").forEach((el, idx) => {
    if (el.open) openDetails.add(detailKey(el, idx));
  });
  const active = document.activeElement;
  let focusId = "";
  let selStart: number | null = null;
  let selEnd: number | null = null;
  if (active instanceof HTMLInputElement || active instanceof HTMLTextAreaElement) {
    if (active.id && root.contains(active)) {
      focusId = active.id;
      selStart = active.selectionStart;
      selEnd = active.selectionEnd;
    }
  }
  return { scrollY: window.scrollY, scrollById, openDetails, focusId, selStart, selEnd };
}

export function restoreDomSnapshot(root: HTMLElement, snap: DomSnapshot): void {
  if (snap.openDetails.size > 0) {
    root.querySelectorAll<HTMLDetailsElement>("details").forEach((el, idx) => {
      if (snap.openDetails.has(detailKey(el, idx))) el.open = true;
    });
  }
  root.querySelectorAll<HTMLElement>(".log-scroll, .chat-box, .palette-list").forEach((el) => {
    const key = el.id || el.className;
    if (key && key in snap.scrollById) el.scrollTop = snap.scrollById[key];
  });
  if (snap.focusId) {
    const target = root.querySelector<HTMLInputElement | HTMLTextAreaElement>(`#${CSS.escape(snap.focusId)}`);
    if (target) {
      target.focus({ preventScroll: true });
      if (snap.selStart !== null && snap.selEnd !== null) {
        try { target.setSelectionRange(snap.selStart, snap.selEnd); } catch { /* input type without selection */ }
      }
    }
  }
  if (window.scrollY !== snap.scrollY) {
    window.scrollTo({ top: snap.scrollY, behavior: "instant" as ScrollBehavior });
  }
}
