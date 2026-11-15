/**
 * The device a press switches to: the next after `current` (or the first, with none active), going round, that has
 * something connected - `current` itself if nothing else has; -1 if nothing at all has.
 */
export function nextIndex(count: number, current: number, isConnected: (index: number) => boolean): number {
	for (let step = 1; step <= count; step++) {
		const index = (current + step) % count;
		if (isConnected(index)) return index;
	}
	return -1;
}
