// SPDX-License-Identifier: MIT
// Silent client for test_speaker_downmix.py. Keep a single PipeWire node.
#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>

static struct pw_stream *stream;
static uint32_t stride;
static bool fallback, choices, encoded;

static void negotiated(void *data, uint32_t id, const struct spa_pod *param)
{
    struct spa_audio_info_raw info = {0};
    if (id != SPA_PARAM_Format)
        return;
    if (param && spa_format_audio_raw_parse(param, &info) < 0)
        abort();
    stride = info.channels * sizeof(int16_t);
}

static void silence(void *data)
{
    struct pw_buffer *b = pw_stream_dequeue_buffer(stream);
    if (!b)
        return;
    struct spa_data *d = b->buffer->datas;
    if (!stride || !d->data)
        abort();
    uint32_t frames = d->maxsize / stride;
    if (b->requested && b->requested < frames)
        frames = b->requested;
    d->chunk->offset = 0;
    d->chunk->stride = stride;
    d->chunk->size = frames * stride;
    memset(d->data, 0, d->chunk->size);
    pw_stream_queue_buffer(stream, b);
}

static void offer(unsigned channels, bool start)
{
    uint8_t storage[1024];
    struct spa_pod_builder builder = SPA_POD_BUILDER_INIT(storage, sizeof(storage));
    struct spa_audio_info_raw info = {
        .format = SPA_AUDIO_FORMAT_S16_LE, .channels = channels, .rate = 48000,
        .position = { SPA_AUDIO_CHANNEL_FL, SPA_AUDIO_CHANNEL_FR,
                      SPA_AUDIO_CHANNEL_FC, SPA_AUDIO_CHANNEL_LFE,
                      SPA_AUDIO_CHANNEL_RL, SPA_AUDIO_CHANNEL_RR,
                      SPA_AUDIO_CHANNEL_SL, SPA_AUDIO_CHANNEL_SR }
    };
    const struct spa_pod *formats[2];
    if (choices) {
        struct spa_pod_frame frame;
        spa_pod_builder_push_object(&builder, &frame, SPA_TYPE_OBJECT_Format, SPA_PARAM_EnumFormat);
        spa_pod_builder_add(&builder,
            SPA_FORMAT_mediaType, SPA_POD_Id(SPA_MEDIA_TYPE_audio),
            SPA_FORMAT_mediaSubtype, SPA_POD_Id(SPA_MEDIA_SUBTYPE_raw),
            SPA_FORMAT_AUDIO_format, SPA_POD_Id(info.format),
            SPA_FORMAT_AUDIO_rate, SPA_POD_Int(info.rate), 0);
        /* Exclude the previous layout to force a new channel count. */
        if (start || channels == 2)
            spa_pod_builder_add(&builder, SPA_FORMAT_AUDIO_channels,
                                SPA_POD_CHOICE_RANGE_Int(channels, channels, channels + 2), 0);
        else
            spa_pod_builder_add(&builder, SPA_FORMAT_AUDIO_channels,
                                SPA_POD_CHOICE_ENUM_Int(3, 6, 6, 8), 0);
        spa_pod_builder_add(&builder, SPA_FORMAT_AUDIO_position,
                            SPA_POD_Array(sizeof(uint32_t), SPA_TYPE_Id, channels, info.position), 0);
        formats[0] = spa_pod_builder_pop(&builder, &frame);
    } else {
        formats[0] = spa_format_audio_raw_build(&builder, SPA_PARAM_EnumFormat, &info);
    }
    if (fallback) {
        info.channels = channels == 2 ? 6 : 2;
        formats[1] = spa_format_audio_raw_build(&builder, SPA_PARAM_EnumFormat, &info);
    }
    if (encoded) {
        /* Offer AC-3 in either order. Both private outputs accept PCM only. */
        struct spa_audio_info_iec958 ac3 = { .codec = SPA_AUDIO_IEC958_CODEC_AC3, .rate = 48000 };
        formats[1] = formats[0];
        formats[start || channels == 2 ? 0 : 1] =
            spa_format_audio_iec958_build(&builder, SPA_PARAM_EnumFormat, &ac3);
    }
    unsigned count = fallback || encoded ? 2 : 1;
    int rc = start ? pw_stream_connect(stream, PW_DIRECTION_OUTPUT, PW_ID_ANY,
                       PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS, formats, count)
                   : pw_stream_update_params(stream, formats, count);
    if (rc < 0)
        abort();
}

static void request(void *loop, int fd, uint32_t mask)
{
    char c;
    if (read(fd, &c, 1) == 1 && (c == '2' || c == '6' || c == '8'))
        offer(c - '0', false);
    else
        pw_main_loop_quit(loop);
}

int main(int argc, char **argv)
{
    const struct pw_stream_events events = {
        PW_VERSION_STREAM_EVENTS, .process = silence, .param_changed = negotiated
    };
    pw_init(&argc, &argv);
    fallback = argc == 2 && !strcmp(argv[1], "--fallback");
    choices = argc == 2 && !strcmp(argv[1], "--choices");
    encoded = argc == 2 && !strcmp(argv[1], "--encoded");
    struct pw_main_loop *main = pw_main_loop_new(NULL);
    struct pw_loop *loop = pw_main_loop_get_loop(main);
    stream = pw_stream_new_simple(loop, "PZ13 format test", pw_properties_new(
        PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CATEGORY, "Playback", NULL), &events, NULL);
    if (!stream || !pw_loop_add_io(loop, STDIN_FILENO, SPA_IO_IN, false, request, main))
        return 1;
    offer(fallback || choices || encoded ? 6 : 2, true);
    int rc = pw_main_loop_run(main);
    pw_stream_destroy(stream);
    pw_main_loop_destroy(main);
    return rc < 0;
}
