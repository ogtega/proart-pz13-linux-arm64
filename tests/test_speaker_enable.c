// SPDX-License-Identifier: GPL-2.0-only
/* VM only. See docs/build-validation.md for the codec excerpts in gate.h. */
#include "gate.h"
#include <linux/unaligned.h>

#define PA WSA884X_PA_FSM_EN
#define WD WSA884X_PDM_WD_CTL
#define DRE WSA884X_DRE_CTL_1
enum fault {
	RESET, RETAIN, LOST_ONCE, IO_ONCE, LOST, UNREADABLE, STALE_PA,
	STALE_DIGITAL, STALE_ALL, LOST_WD, LOST_ENABLE, WRONG_ID, ZERO, DETACH,
	FAIL_SYNC, LOSE_ACTIVE_WD, STALE_AFTER, BAD_NEIGHBOR, START_TIMEOUT,
	START_UNREADABLE, ACTIVE_RESET, NORMAL_STOP, IDLE_REPLAY,
	IDLE_ONCE, LOST_GAIN, GAIN_READ1, GAIN_READ2, GAIN_WRITE, STUCK_HIGH,
	LATE_DISARM, LATE_RESTART, DOUBLE_MUTE, MOVED, MOVED_GAIN, MOVED_OK,
	REPLAY, REPLAY_LOST_GAIN, END
};

static struct sdw_slave slave;
static u8 regs[WSA884X_NUM_REGISTERS];
static int starts, stops, wd_clears, bypasses, adc_writes;
static enum fault fault;
static int gain_reads, gain_writes, missed;
static u8 stale_mask;

static int write_bus(void *ctx, const void *buf, size_t len)
{
	const u8 *p = buf;
	unsigned int reg = get_unaligned_le32(p);

	if (len < 5 || reg >= sizeof(regs) || len - 4 > sizeof(regs) - reg)
		return -EINVAL;
	for (p += 4, len -= 4; len; len--, reg++, p++) {
		if (reg == DRE && !(*p & 1)) {
			gain_writes++;
			if (fault == GAIN_WRITE)
				return -EIO;
			if (fault == LOST_GAIN || fault == REPLAY_LOST_GAIN)
				continue;
		}
		if (reg == PA && (*p & 1)) {
			starts++;
			if (fault == LOST_ENABLE)
				continue;
			if (fault == START_TIMEOUT) {
				regs[PA] = *p;
				return -ETIMEDOUT;
			}
		} else if (reg == PA) {
			stops++;
			if (fault == IO_ONCE && stops == 1)
				return -EIO;
			if (((fault == LOST_ONCE || fault == IDLE_ONCE) && stops == 1) ||
			    fault == LOST || fault == STALE_AFTER || fault == IDLE_REPLAY ||
			    fault == REPLAY || fault == REPLAY_LOST_GAIN ||
			    (fault >= STALE_PA && fault <= STALE_ALL) || fault == FAIL_SYNC)
				continue;
		}
		if (reg == WSA884X_PA_FSM_BYP0 && *p)
			bypasses++;
		if (reg == WSA884X_TADC_VALUE_CTL)
			adc_writes++;
		if (reg == WD && !(*p & 1))
			wd_clears++;
		if (reg == WD && fault == LOST_WD)
			continue;
		regs[reg] = *p;
	}
	return 0;
}

/* Assign by register, independent of read order or early return. */
static bool idle_reply(unsigned int reg)
{
	if (!stops)
		return false;
	if (fault == IDLE_ONCE || fault == IDLE_REPLAY)
		return true;
	if (fault == STALE_AFTER)
		return reg != DRE;
	if (fault != REPLAY && fault != REPLAY_LOST_GAIN)
		return false;

	switch (reg) {
	case PA:
		return stale_mask & BIT(0);
	case DRE:
		return stale_mask & BIT(gain_writes ? 5 : 1);
	case WSA884X_PA_FSM_STA0:
		return stale_mask & BIT(2);
	case WSA884X_PA_STATUS4:
		return stale_mask & BIT(3);
	case WSA884X_PA_STATUS5:
		return stale_mask & BIT(4);
	default:
		return false;
	}
}

static int read_bus(void *ctx, const void *buf, size_t n, void *out, size_t len)
{
	unsigned int reg = get_unaligned_le32(buf);
	bool active = regs[PA] & 1;
	u8 val;

	if (n != 4 || len != 1 || reg >= sizeof(regs))
		return -EINVAL;
	val = regs[reg];
	if (reg == PA && (fault == UNREADABLE ||
			  (fault == START_UNREADABLE && active)))
		return -EIO;
	if (reg == PA && fault == BAD_NEIGHBOR && active)
		val ^= BIT(6);
	if (reg == DRE && stops &&
	    ((fault == MOVED && !gain_writes) || (fault == MOVED_GAIN && gain_writes))) {
		slave.dev_num++;
		return -EIO;
	}
	if (reg == DRE && stops && gain_writes && fault == MOVED_OK)
		slave.dev_num++;
	if (reg == DRE && stops) {
		gain_reads++;
		if ((fault == GAIN_READ1 && gain_reads == 1) ||
		    (fault == GAIN_READ2 && gain_reads == 2))
			return -EIO;
		if (fault == STUCK_HIGH)
			val |= 1;
	}
	if (idle_reply(reg)) {
		active = false;
		if (reg == PA || reg == DRE)
			val &= ~1;
	}
	if (reg == PA && fault >= STALE_PA && fault <= STALE_ALL)
		val &= ~1;
	if (reg == WSA884X_PA_FSM_STA0)
		val = active && fault != STALE_DIGITAL && fault != STALE_ALL ? 0x2f : 0;
	if (reg == WSA884X_PA_STATUS4)
		val = active && fault != STALE_ALL ? 0x1e : 0x6f;
	if (reg == WSA884X_PA_STATUS5)
		val = active && fault != STALE_ALL ? 0x6b : 0xc0;
	if (reg == WSA884X_BUS_ID && fault == WRONG_ID)
		val ^= 1;
	*(u8 *)out = fault == ZERO ? 0 : val;
	return 0;
}

static const struct regmap_bus bus = { .read = read_bus, .write = write_bus };

#define CHECK(expr) do { if (!(expr)) { \
	pr_err("QUIET failed id=%d case=%d line=%d PA=%x WD=%x starts=%d stops=%d\n", \
	       id, test, __LINE__, regs[PA], regs[WD], starts, stops); \
	goto out; \
} } while (0)

static int trial(struct device *dev, int id, enum fault test, u8 bits)
{
	struct wsa884x_priv w = { .dev = dev, .slave = &slave, .hw_init = true, .pz13 = true };
	unsigned int i, cached;
	int ret, rc = -EINVAL;

	mutex_init(&w.sp_lock);
	memset(regs, 0, sizeof(regs));
	for (i = 0; i < ARRAY_SIZE(wsa884x_defaults); i++)
		regs[wsa884x_defaults[i].reg] = wsa884x_defaults[i].def;
	regs[WSA884X_BUS_ID] = slave.id.unique_id = id;
	regs[WSA884X_CHIP_ID2] = 4;
	slave.status = SDW_SLAVE_ATTACHED;
	slave.probed = true;
	slave.dev_num = id + 1;
	w.regmap = regmap_init(dev, &bus, NULL, &wsa884x_regmap_config);
	if (IS_ERR(w.regmap))
		return PTR_ERR(w.regmap);
	starts = stops = wd_clears = 0;
	fault = RESET;
	CHECK(wsa884x_pz13_gate(&w, WSA884X_ENABLE) < 0 && !starts);
	if (test == LOST_WD || test == WRONG_ID || test == ZERO || test == DETACH) {
		fault = test;
		if (test == DETACH)
			slave.status = SDW_SLAVE_UNATTACHED;
		CHECK(wsa884x_pz13_gate(&w, WSA884X_ARM) < 0);
		CHECK(wsa884x_pz13_gate(&w, WSA884X_ENABLE) < 0 && !starts);
		goto pass;
	}

	CHECK(!wsa884x_pz13_gate(&w, WSA884X_ARM));
	CHECK(regs[WD] & 1);
	if (test == LOST_ENABLE || test == LOSE_ACTIVE_WD ||
	    test == START_TIMEOUT || test == START_UNREADABLE) {
		if (test == LOSE_ACTIVE_WD)
			regs[WD] = 0;
		fault = test;
		CHECK(wsa884x_pz13_gate(&w, WSA884X_ENABLE) < 0 && !w.armed);
		CHECK(!regs[PA] && starts == (test != LOSE_ACTIVE_WD));
		if (test != LOSE_ACTIVE_WD) {
			CHECK(w.pa_fault && (regs[WD] & 1));
			fault = RESET;
			CHECK(wsa884x_pz13_gate(&w, WSA884X_ARM) < 0);
			CHECK(wsa884x_pz13_gate(&w, WSA884X_ENABLE) < 0 && starts == 1);
		}
		goto pass;
	}
	CHECK(!wsa884x_pz13_gate(&w, WSA884X_ENABLE));
	CHECK(regs[PA] == 1 && starts == 1);
	CHECK(!regmap_read(w.regmap, PA, &cached) && !cached);
	gain_reads = gain_writes = stops = 0;
	stale_mask = bits;
	fault = test;
	if (test == RETAIN || test == RESET || test == FAIL_SYNC || test == ACTIVE_RESET) {
		if (test == RESET)
			CHECK(!wsa884x_pz13_gate(&w, WSA884X_MUTE));
		regcache_cache_only(w.regmap, true);
		regcache_mark_dirty(w.regmap);
		regs[PA] = bits | (test != RESET && test != ACTIVE_RESET);
		regcache_cache_only(w.regmap, false);
		scoped_guard(mutex, &slave.sdw_dev_lock)
			ret = wsa884x_sync(&w);
		CHECK(!w.armed && starts == 1);
		CHECK(wsa884x_pz13_gate(&w, WSA884X_ENABLE) < 0 && starts == 1);
		if (test == ACTIVE_RESET) {
			CHECK(ret < 0 && w.pa_fault && !regs[PA]);
			goto pass;
		}
		if (test == FAIL_SYNC) {
			CHECK(ret < 0 && regs[PA] == 1 && (regs[WD] & 1));
			goto pass;
		}
		CHECK(!ret && regs[PA] == bits);
		CHECK(!wsa884x_pz13_gate(&w, WSA884X_ARM));
		CHECK(!wsa884x_pz13_gate(&w, WSA884X_ENABLE) && starts == 2);
		CHECK(!wsa884x_pz13_gate(&w, WSA884X_MUTE) && regs[PA] == bits);
		CHECK(!wsa884x_pz13_gate(&w, WSA884X_ENABLE) && starts == 3);
		CHECK(!wsa884x_pz13_gate(&w, WSA884X_DISARM) && (regs[WD] & 1));
		CHECK(regs[PA] == bits);
	} else {
		ret = wsa884x_pz13_gate(&w, WSA884X_MUTE);
		if (test == MOVED || test == MOVED_GAIN || test == MOVED_OK) {
			CHECK(ret < 0 && w.pa_fault && !w.armed && stops == 1);
			CHECK(!regs[PA] && gain_writes == (test != MOVED));
			goto pass;
		}
		if (test == REPLAY || test == REPLAY_LOST_GAIN) {
			/*
			 * Idle replies in order: enable, gain, FSM, two analog,
			 * gain. Stale PA replies with the expected gain transition
			 * still hide a failed stop. Bit 5 can hide lost gain too.
			 */
			bool blind = bits == 0x3d || (bits == 0x1d && test == REPLAY);

			CHECK(regs[PA] && starts == 1);
			CHECK(gain_writes == ((bits & 0x1f) == 0x1d));
			if (blind) {
				CHECK(!ret && !w.pa_fault && stops == 1 && gain_reads == 2);
				missed++;
				fault = RESET;
				CHECK(wsa884x_pz13_gate(&w, WSA884X_DISARM) < 0);
				CHECK(w.pa_fault && !regs[PA]);
				goto pass;
			}
		}
		if (test == DOUBLE_MUTE || test == LATE_DISARM || test == LATE_RESTART) {
			CHECK(!ret && !regs[PA] && !(regs[DRE] & 1) && !w.pa_fault);
			if (test == DOUBLE_MUTE) {
				CHECK(!wsa884x_pz13_gate(&w, WSA884X_MUTE));
				CHECK(!wsa884x_pz13_gate(&w, WSA884X_ENABLE) && starts == 2);
				CHECK(!wsa884x_pz13_gate(&w, WSA884X_MUTE));
				goto pass;
			}
			/* Communication recovers with PA unexpectedly on. */
			regs[PA] |= 1;
			if (test == LATE_DISARM)
				ret = wsa884x_pz13_gate(&w, WSA884X_DISARM);
			else
				ret = wsa884x_pz13_gate(&w, WSA884X_ENABLE);
			CHECK(ret < 0 && !regs[PA] && w.pa_fault && starts == 1);
			CHECK(wsa884x_pz13_gate(&w, WSA884X_ARM) < 0);
			goto pass;
		}
		if (test == STALE_AFTER || test == NORMAL_STOP) {
			long temp = -1;

			/* Post-write stale replies remain indistinguishable from success. */
			CHECK(!ret && !w.pa_fault && !w.expected_pa);
			CHECK(gain_reads == 2 && gain_writes == 1 && stops == 1);
			CHECK(!wsa884x_pz13_gate(&w, WSA884X_DISARM));
			CHECK(regs[PA] == (test == STALE_AFTER));
			bypasses = adc_writes = 0;
			ret = wsa884x_get_temp(&w, &temp);
			CHECK(ret == -ENODATA && temp == -1 && !bypasses && !adc_writes);
			if (test == NORMAL_STOP) {
				/* Other boards still attempt conversion with the dummy trim. */
				w.pz13 = false;
				CHECK(wsa884x_get_temp(&w, &temp) == -EINVAL);
				CHECK(bypasses == 1 && adc_writes == 2);
			}
		} else {
			CHECK(ret < 0 && w.pa_fault && !w.armed);
			if (test >= IDLE_REPLAY && test <= STUCK_HIGH) {
				CHECK(stops == 2 && starts == 1);
				CHECK(gain_writes == (test == LOST_GAIN || test == GAIN_READ2 ||
						      test == GAIN_WRITE || test == STUCK_HIGH));
				if (test == IDLE_ONCE)
					CHECK(!regs[PA]);
			}
			CHECK(wsa884x_pz13_gate(&w, WSA884X_ENABLE) < 0 && starts == 1);
			if (test == IO_ONCE || test == LOST_ONCE)
				CHECK(!regs[PA] && stops == 2);
			CHECK(wsa884x_pz13_gate(&w, WSA884X_DISARM) < 0);
			CHECK(regs[PA] == (test == LOST || test == IDLE_REPLAY ||
					   test == REPLAY || test == REPLAY_LOST_GAIN ||
					   (test >= STALE_PA && test <= STALE_ALL)));
			/* Restoring communications permits a clear, never a new start. */
			fault = RESET;
			regcache_mark_dirty(w.regmap);
			scoped_guard(mutex, &slave.sdw_dev_lock)
				ret = wsa884x_sync(&w);
			CHECK(ret < 0 && !regs[PA] && w.pa_fault);
			CHECK(wsa884x_pz13_gate(&w, WSA884X_ARM) < 0);
			CHECK(wsa884x_pz13_gate(&w, WSA884X_ENABLE) < 0);
		}
		CHECK(!w.armed && starts == 1 && (regs[WD] & 1));
	}
pass:
	CHECK(!wd_clears);
	rc = 0;
out:
	regmap_exit(w.regmap);
	return rc;
}

static int __init test_init(void)
{
	struct device *dev = root_device_register("test-speaker-enable");
	int id, test, bit, last, n = 0, ret = 0;

	if (IS_ERR(dev))
		return PTR_ERR(dev);
	mutex_init(&slave.sdw_dev_lock);
	for (id = 0; id < 2 && !ret; id++)
		for (test = 0; test < END && !ret; test++) {
			last = test <= RETAIN ? 7 : 0;
			if (test == REPLAY || test == REPLAY_LOST_GAIN)
				last = 63;
			for (bit = 0; bit <= last && !ret; bit++) {
				u8 bits = test <= RETAIN && bit ? BIT(bit) : bit;

				ret = trial(dev, id, test, bits);
				n++;
			}
		}
	root_device_unregister(dev);
	pr_info("QUIET trials=%d replay_misses=%d ret=%d\n", n, missed, ret);
	return ret;
}
module_init(test_init);
MODULE_DESCRIPTION("PZ13 codec enable and shutdown simulation");
MODULE_LICENSE("GPL");
