// SPDX-License-Identifier: GPL-2.0-only
/* Disposable QEMU virt only. Extract the PCM callbacks as in docs/build-validation.md. */
#include <linux/module.h>
#include <linux/of.h>
#include <sound/pcm_params.h>
#include <sound/soc.h>

enum { PERIOD = 480, BYTES = PERIOD * 8, RING = 8 };
static struct snd_soc_component component;
static unsigned int sends, fail_at, last_slot;

#ifdef REPLIES
#include "q6apm.h"
#include "runtime.h"
static struct q6apm_dai_rtd stream;
static struct q6apm_graph graph;
static struct audioreach_graph_info info = { .mem_map_handle = 37 };
static struct audioreach_graph ar;
static gpr_port_t port;
static int stop_result;
static struct reply {
	u32 token;
	struct data_cmd_rsp_wr_sh_mem_ep_data_buffer_done_v2 done;
} sent[3 * RING];

static struct gpr_pkt *packet(int bytes, u32 token)
{
	struct gpr_pkt *pkt = kzalloc(GPR_HDR_SIZE + bytes, GFP_KERNEL);

	if (!pkt)
		return ERR_PTR(-ENOMEM);
	pkt->hdr.token = token;
	return pkt;
}

static int send_packet(struct gpr_pkt *pkt)
{
	struct apm_data_cmd_wr_sh_mem_ep_data_buffer_v2 *w = (void *)pkt + GPR_HDR_SIZE;

	if (sends >= ARRAY_SIZE(sent) || w->buf_size != BYTES)
		return -EINVAL;
	last_slot = (w->buf_addr_lsw - lower_32_bits(stream.phys)) / BYTES;
	sent[sends++] = (struct reply){
		.token = pkt->hdr.token,
		.done = { .buf_addr_lsw = w->buf_addr_lsw, .buf_addr_msw = w->buf_addr_msw,
			  .mem_map_handle = w->mem_map_handle },
	};
	return sends == fail_at ? -EIO : 64;
}

#define audioreach_alloc_pkt(size, op, token, src, dst) packet(size, token)
#define audioreach_gpr_dest_domain(...) 0
#define gpr_send_port_pkt(port, pkt) send_packet(pkt)
int q6apm_graph_stop(struct q6apm_graph *g)
{
	return stop_result;
}

int q6apm_free_fragments(struct q6apm_graph *g, unsigned int dir)
{
	kfree(g->rx_data.buf);
	g->rx_data.buf = NULL;
	return 0;
}
#else
enum { Q6APM_STREAM_STOPPED = 1, Q6APM_STREAM_RUNNING };
struct q6apm_dai_rtd {
	void *graph;
	snd_pcm_uframes_t queue_ptr;
	unsigned int state, last_pos_index, pcm_count, bits_per_sample, pcm_size;
	unsigned int push_pull_size, periods;
	bool queue_failed;
};
struct audioreach_module_config {
	int direction, sample_rate, num_channels, bit_width, fmt;
};
static struct q6apm_dai_rtd stream;
static unsigned int slot;

static int q6apm_write_async(void *graph, unsigned int bytes, int a, int b, int flags)
{
	/* q6apm_write_async advances dsp_buf before gpr_send_port_pkt. */
	last_slot = slot;
	slot = (slot + 1) % RING;
	if (++sends > RING || bytes != BYTES)
		return -EINVAL;
	return sends == fail_at ? -EIO : 64;
}

#define NO_TIMESTAMP 0
#define q6apm_alloc_fragments(...) (slot = 0)
#define q6apm_graph_stop(...) do {} while (0)
#define q6apm_free_fragments(...) do {} while (0)
#endif
#define snd_soc_component_get_drvdata(c) ((void *)(c))
#define audioreach_set_default_channel_mapping(...) do {} while (0)
#define q6apm_is_graph_in_push_pull_mode(...) false
#define q6apm_push_pull_config(...) 0
#define q6apm_register_watermark_event(...) 0
#define q6apm_graph_media_format_pcm(g, c) ((c)->num_channels == 4 ? 0 : -EINVAL)
#define q6apm_graph_media_format_shmem(...) 0
#define q6apm_graph_prepare(...) 0
#define q6apm_graph_start(...) 0
#define q6apm_read(...) do {} while (0)
#include "queue.h"

static int queue_open(struct snd_pcm_substream *s)
{
#ifdef REPLIES
	graph = (struct q6apm_graph){
		.cb = event_handler, .priv = &stream, .dev = component.dev, .ar_graph = &ar,
		.info = &info, .port = &port, .shm_iid = 42,
#ifdef ORDERED
		.ordered_pcm = true,
#endif
	};
	mutex_init(&graph.lock);
	stream = (struct q6apm_dai_rtd){
		.graph = &graph, .bits_per_sample = 16, .pcm_size = RING * BYTES,
		.substream = s, .periods = RING, .phys = 0x123400000ULL,
	};
	stop_result = 0;
#else
	stream = (struct q6apm_dai_rtd){ .graph = &component, .bits_per_sample = 16 };
#endif
	s->runtime->private_data = &stream;
	s->runtime->hw = (struct snd_pcm_hardware){
		.info = SNDRV_PCM_INFO_INTERLEAVED | SNDRV_PCM_INFO_NO_REWINDS |
			SNDRV_PCM_INFO_SYNC_APPLPTR,
		.formats = SNDRV_PCM_FMTBIT_S16_LE, .rates = SNDRV_PCM_RATE_48000,
		.rate_min = 48000, .rate_max = 48000, .channels_min = 4, .channels_max = 4,
		.period_bytes_min = BYTES, .period_bytes_max = BYTES,
		.periods_min = RING, .periods_max = RING, .buffer_bytes_max = RING * BYTES,
	};
	sends = fail_at = 0;
	return 0;
}

static int queue_close(struct snd_pcm_substream *s)
{
#ifdef REPLIES
	kfree(graph.rx_data.buf);
#endif
	return 0;
}
static int prepare(struct snd_pcm_substream *s) { return q6apm_dai_prepare(&component, s); }
static int ack(struct snd_pcm_substream *s) { return q6apm_dai_ack(&component, s); }
static snd_pcm_uframes_t pointer(struct snd_pcm_substream *s)
{
#ifdef REPLIES
	return q6apm_dai_pointer(&component, s);
#else
	return 0;
#endif
}

static int trigger(struct snd_pcm_substream *s, int cmd)
{
	return q6apm_dai_trigger(&component, s, cmd);
}

static const struct snd_pcm_ops ops = {
	.open = queue_open, .close = queue_close, .ioctl = snd_pcm_lib_ioctl,
	.prepare = prepare, .ack = ack, .trigger = trigger, .pointer = pointer,
};

#define CHECK(x) do { if (!(x)) { err = __LINE__; goto out; } } while (0)

#ifdef REPLIES
static void complete_write(struct reply r, int size_delta, int port_delta)
{
	struct gpr_resp_pkt data = {
		.hdr = { .opcode = DATA_CMD_RSP_WR_SH_MEM_EP_DATA_BUFFER_DONE_V2,
			 .token = r.token, .src_port = graph.shm_iid + port_delta },
		.payload = &r.done, .payload_size = sizeof(r.done) + size_delta,
	};

	graph_callback(&data, &graph, 0);
}
#endif

static int exercise(struct snd_pcm *pcm, unsigned int scenario)
{
	static char data[3 * BYTES];
	struct snd_pcm_hw_params params;
	struct file file = { .f_flags = O_NONBLOCK };
	struct snd_pcm_substream *s = NULL;
	struct snd_pcm_runtime *r;
	int i, err = 0;

	CHECK(!snd_pcm_open_substream(pcm, SNDRV_PCM_STREAM_PLAYBACK, &file, &s));
	_snd_pcm_hw_params_any(&params);
	CHECK(!snd_pcm_kernel_ioctl(s, SNDRV_PCM_IOCTL_HW_PARAMS, &params));
	CHECK(!snd_pcm_kernel_ioctl(s, SNDRV_PCM_IOCTL_PREPARE, NULL));
	r = s->runtime;
	r->start_threshold = r->boundary;
	for (i = 1; i < PERIOD; i++)
		CHECK(snd_pcm_kernel_write(s, data, 1) == 1 && !sends);
	CHECK(snd_pcm_kernel_write(s, data, 1) == 1 && sends == 1 && !last_slot);
#ifdef REPLIES
	if (scenario >= 5) {
		struct reply bad = sent[0];

		CHECK(snd_pcm_kernel_write(s, data, PERIOD * 2) == PERIOD * 2);
		if (scenario == 19) {
			/* Same DMA addresses, endpoint and handle on a new open. */
			snd_pcm_release_substream(s);
			s = NULL;
			CHECK(!snd_pcm_open_substream(pcm, SNDRV_PCM_STREAM_PLAYBACK, &file, &s));
			_snd_pcm_hw_params_any(&params);
			CHECK(!snd_pcm_kernel_ioctl(s, SNDRV_PCM_IOCTL_HW_PARAMS, &params));
			CHECK(!snd_pcm_kernel_ioctl(s, SNDRV_PCM_IOCTL_PREPARE, NULL));
			r = s->runtime;
			r->start_threshold = r->boundary;
			CHECK(snd_pcm_kernel_write(s, data, PERIOD * 3) == PERIOD * 3);
		}
		if (scenario == 17) {
			long frames;

			CHECK(snd_pcm_kernel_write(s, data, PERIOD * 3) == PERIOD * 3);
			CHECK(snd_pcm_kernel_write(s, data, PERIOD * 2) == PERIOD * 2);
			CHECK(sends == RING);
			CHECK(!snd_pcm_kernel_ioctl(s, SNDRV_PCM_IOCTL_START, NULL));
			complete_write(sent[1], 0, 0);
			CHECK(!memchr_inv(r->dma_area, 0, BYTES));
			memset(data, 0x17, BYTES);
			frames = snd_pcm_kernel_write(s, data, PERIOD);
			memset(data, 0, BYTES);
			pr_info("queue-test full ring retry=%ld sends=%u last=%u\n",
				frames, sends, last_slot);
#ifdef ORDERED
			CHECK(frames == -EPIPE && sends == RING);
			CHECK(!memchr_inv(r->dma_area, 0, BYTES));
#else
			CHECK(frames == PERIOD && sends == RING + 1 && !last_slot);
			CHECK(!memchr_inv(r->dma_area, 0x17, BYTES));
#endif
			goto out;
		}
		if (scenario == 18) {
			bad.done.status = 1;
			complete_write(bad, 0, 0);
#ifdef ORDERED
			CHECK(snd_pcm_kernel_ioctl(s, SNDRV_PCM_IOCTL_START, NULL) < 0);
			CHECK(snd_pcm_kernel_ioctl(s, SNDRV_PCM_IOCTL_PREPARE, NULL) == -EIO);
#else
			CHECK(!snd_pcm_kernel_ioctl(s, SNDRV_PCM_IOCTL_START, NULL));
#endif
			goto out;
		}
		if (scenario == 16) {
			stop_result = -EIO;
			err = snd_pcm_kernel_ioctl(s, SNDRV_PCM_IOCTL_PREPARE, NULL);
#ifdef ORDERED
			CHECK(err == -EIO);
			stop_result = 0;
			CHECK(snd_pcm_kernel_ioctl(s, SNDRV_PCM_IOCTL_PREPARE, NULL) == -EIO);
#else
			CHECK(!err);
#endif
			err = 0;
			goto out;
		}
		CHECK(!snd_pcm_kernel_ioctl(s, SNDRV_PCM_IOCTL_START, NULL));
		if (scenario == 5 || scenario == 6) {
			for (i = 0; i < (scenario == 5 ? RING * 2 : RING); i++) {
				CHECK(i < sends && sent[i].done.buf_addr_lsw ==
				      lower_32_bits(stream.phys) + (i % RING) * BYTES);
				complete_write(sent[i], 0, 0);
#ifdef ORDERED
				CHECK(pointer(s) == ((i + 1) % RING) * PERIOD);
#endif
				CHECK(snd_pcm_kernel_write(s, data, PERIOD) == PERIOD);
			}
			if (scenario == 5)
				goto out;
		} else if (scenario == 7) {
			bad = sent[1];
		} else if (scenario == 8) {
			bad.done.status = 1;
		} else if (scenario == 9) {
			bad.done.md_status = 1;
		} else if (scenario == 10) {
			bad.done.mem_map_handle++;
		} else if (scenario == 11) {
			bad.done.buf_addr_msw++;
		} else if (scenario == 12) {
			complete_write(sent[0], 0, 0);
		} else if (scenario == 15) {
			CHECK(!snd_pcm_kernel_ioctl(s, SNDRV_PCM_IOCTL_DROP, NULL));
			complete_write(sent[1], 0, 0);
#ifdef ORDERED
			CHECK(!pointer(s));
#endif
			CHECK(!snd_pcm_kernel_ioctl(s, SNDRV_PCM_IOCTL_PREPARE, NULL));
			CHECK(snd_pcm_kernel_write(s, data, PERIOD * 2) == PERIOD * 2);
			CHECK(!snd_pcm_kernel_ioctl(s, SNDRV_PCM_IOCTL_START, NULL));
		}
		complete_write(bad, scenario == 13 ? -4 : 0, scenario == 14);
		pr_info("queue-test reply=%u position=%ld state=%d\n",
			scenario, (long)pointer(s), snd_pcm_get_state(s));
#ifdef ORDERED
		CHECK(pointer(s) == SNDRV_PCM_POS_XRUN);
		CHECK(snd_pcm_get_state(s) == SNDRV_PCM_STATE_XRUN);
		complete_write(sent[1], 0, 0);
		CHECK(pointer(s) == SNDRV_PCM_POS_XRUN);
		CHECK(snd_pcm_kernel_ioctl(s, SNDRV_PCM_IOCTL_PREPARE, NULL) == -EIO);
#else
		CHECK(pointer(s) == (scenario == 7 ? 2 : 1) * PERIOD - 1);
#endif
		goto out;
	}
#endif
	if (scenario == 4) {
		CHECK(snd_pcm_kernel_write(s, data, PERIOD * 2) == PERIOD * 2);
		CHECK(sends == 3 && last_slot == 2);
		CHECK(!snd_pcm_kernel_ioctl(s, SNDRV_PCM_IOCTL_START, NULL));
		CHECK(!snd_pcm_kernel_ioctl(s, SNDRV_PCM_IOCTL_DROP, NULL));
		CHECK(!snd_pcm_kernel_ioctl(s, SNDRV_PCM_IOCTL_PREPARE, NULL));
		CHECK(snd_pcm_kernel_write(s, data, PERIOD) == PERIOD);
		CHECK(sends == 4 && !last_slot);
	} else if (!scenario) {
		CHECK(!snd_pcm_kernel_ioctl(s, SNDRV_PCM_IOCTL_PREPARE, NULL));
		CHECK(snd_pcm_kernel_write(s, data, PERIOD) == PERIOD);
#ifdef GUARDED
		CHECK(sends == 2 && !last_slot);
		stream.queue_ptr = r->boundary - PERIOD;
		r->control->appl_ptr = 0;
		CHECK(ack(s) >= 0 && !stream.queue_ptr && sends == 3);
		r->control->appl_ptr = r->buffer_size + 1;
		CHECK(ack(s) == -EINVAL && sends == 3);
		r->control->appl_ptr = 0;
#else
		CHECK(sends == 1);
#endif
	} else {
		if (scenario == 3)
			CHECK(!snd_pcm_kernel_ioctl(s, SNDRV_PCM_IOCTL_START, NULL));
		fail_at = scenario == 1 ? 2 : 3;
		CHECK(snd_pcm_kernel_write(s, data, PERIOD * 2) < 0);
		CHECK(sends == fail_at && r->control->appl_ptr == PERIOD);
#ifdef GUARDED
		if (scenario == 3)
			CHECK(snd_pcm_get_state(s) == SNDRV_PCM_STATE_XRUN);
		CHECK(snd_pcm_kernel_write(s, data, PERIOD * 2) < 0 && sends == fail_at);
		CHECK(snd_pcm_kernel_ioctl(s, SNDRV_PCM_IOCTL_START, NULL) < 0);
		CHECK(trigger(s, SNDRV_PCM_TRIGGER_RESUME) == -EIO);
		CHECK(trigger(s, SNDRV_PCM_TRIGGER_PAUSE_RELEASE) == -EIO);
		CHECK(snd_pcm_kernel_ioctl(s, SNDRV_PCM_IOCTL_PREPARE, NULL) == -EIO);
		CHECK(sends == fail_at);
#else
		CHECK(snd_pcm_kernel_write(s, data, PERIOD * 2) == PERIOD * 2);
		CHECK(sends == 4 && last_slot == 3);
#endif
	}
out:
	pr_info("queue-test case=%u sends=%u last=%u error_line=%d\n",
		scenario, sends, last_slot, err);
	if (s)
		snd_pcm_release_substream(s);
	return err ? -EINVAL : 0;
}

static int __init queue_test(void)
{
	struct device *dev;
	struct snd_card *card;
	struct snd_pcm *pcm;
	int err, i;

	if (!of_machine_is_compatible("linux,dummy-virt"))
		return -ENODEV;
	dev = root_device_register("queue-test");
	if (IS_ERR(dev))
		return PTR_ERR(dev);
	err = snd_card_new(dev, -1, "Queue", THIS_MODULE, 0, &card);
	if (err)
		goto unregister;
	component.dev = dev;
	err = snd_pcm_new(card, "Queue", 0, 1, 0, &pcm);
	if (!err) {
		pcm->nonatomic = true;
		snd_pcm_set_ops(pcm, SNDRV_PCM_STREAM_PLAYBACK, &ops);
		err = snd_pcm_set_fixed_buffer_all(pcm, SNDRV_DMA_TYPE_VMALLOC,
						   NULL, RING * BYTES);
	}
#ifdef REPLIES
	for (i = 0; !err && i < 20; i++)
#else
	for (i = 0; !err && i < 5; i++)
#endif
		err = exercise(pcm, i);
	snd_card_free(card);
unregister:
	root_device_unregister(dev);
	return err;
}
module_init(queue_test);
MODULE_DESCRIPTION("ALSA playback queue regression for dummy-virt");
MODULE_LICENSE("GPL");
