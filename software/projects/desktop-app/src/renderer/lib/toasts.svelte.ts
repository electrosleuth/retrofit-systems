export interface Toast {
    id: number;
    kind: 'error' | 'info';
    message: string;
}

const TOAST_MS = 5000;

class Toasts {
    items = $state<Toast[]>([]);
    private next_id = 1;

    show(message: string, kind: Toast['kind'] = 'error') {
        const id = this.next_id++;
        this.items.push({ id, kind, message });
        setTimeout(() => this.dismiss(id), TOAST_MS);
    }

    dismiss(id: number) {
        this.items = this.items.filter(t => t.id !== id);
    }
}

export const toasts = new Toasts();
