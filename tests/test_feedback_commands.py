# SPDX-License-Identifier: MIT
"""Replay graph control replies without loading a driver or opening a PCM."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


@unittest.skipUnless(shutil.which('cc'), 'requires a C compiler')
class FeedbackCommands(unittest.TestCase):
    def test_command_replies(self):
        patch = Path(__file__).resolve().parents[1] / 'patches/56-asoc-pz13-feedback-commands.patch'
        lines = '\n'.join(s[1:] for s in patch.read_text().splitlines() if s.startswith('+'))
        code = lines[lines.index('#define FEEDBACK_GRAPH_TAG'):lines.index('static void q6apm_drop_graph')]
        with tempfile.TemporaryDirectory() as work:
            subprocess.run(['cc', '-std=gnu11', '-Wall', '-Wextra', '-Werror',
                            '-x', 'c', '-', '-o', 'commands'], cwd=work,
                           text=True, input=MOCK + code + CASES, check=True)
            subprocess.run(['./commands'], cwd=work, timeout=10, check=True)


MOCK = r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <errno.h>
#include <string.h>
#ifndef EREMOTEIO
#define EREMOTEIO 121
#endif
typedef uint32_t u32;
typedef uint64_t u64, atomic64_t;
#define BIT(n) (1U<<(n))
#define ATOMIC64_INIT(v) (v)
#define atomic64_inc_return(p) (++*(p))
#define atomic64_set(p,v) (*(p)=(v))
#define atomic64_read(p) (*(p))
#define atomic64_xchg(p,v) __atomic_exchange_n(p,v,__ATOMIC_SEQ_CST)
static u64 atomic64_cmpxchg(u64 *p,u64 old,u64 value) {
    __atomic_compare_exchange_n(p,&old,value,false,__ATOMIC_SEQ_CST,__ATOMIC_SEQ_CST);
    return old;
}
#define WRITE_ONCE(p,v) ((p)=(v))
#define wait_event_timeout(q,c,t) (c)
#define wake_up(p) ((void)0)
#define guard(t) LOCK
#define LOCK(p) int *held __attribute__((cleanup(unlock)))=(p);assert(!(*held)++)
static void unlock(int **p) {assert(--**p==0);}
#define GPR_BASIC_RSP_RESULT 99
#define GPR_DOMAIN_ID_APPS 3
#define APM_MODULE_INSTANCE_ID 1
#define GPR_APM_MODULE_IID 1
#define audioreach_gpr_dest_domain(d) 4
struct gpr_hdr {u32 opcode,token,src_port,dest_port,src_domain,dest_domain,pkt_size:24;};
struct gpr_ibasic_rsp_result_t {u32 opcode,status;};
struct gpr_pkt {struct gpr_hdr hdr;};
struct gpr_resp_pkt {struct gpr_hdr hdr;void *payload;int payload_size;};
struct q6apm;
static int gpr_send_pkt(struct q6apm *a,struct gpr_pkt *p);
enum { OPEN=1, PREPARE, START, APM_CMD_GRAPH_STOP, APM_CMD_GRAPH_CLOSE };
struct q6apm {
    int lock;
    struct q6apm *gdev;
    bool feedback_failed;
    atomic64_t feedback_command;
};
"""


CASES = r"""
static int inject, sent;
static u32 previous;
static int gpr_send_pkt(struct q6apm *a,struct gpr_pkt *p)
{
    struct gpr_ibasic_rsp_result_t r={p->hdr.opcode,0};
    struct gpr_resp_pkt x={{99,p->hdr.token,1,1,4,3,0},&r,sizeof(r)};
    assert(a->lock && p->hdr.dest_domain==4 && (p->hdr.token & FEEDBACK_GRAPH_TAG));
    assert(p->hdr.token>previous);
    sent++;
    int k=inject;
    switch (k) {
    case 1: r.status=6; break;
    case 2: return p->hdr.pkt_size;
    case 3: x.hdr.token=previous; break;
    case 4: r.opcode++; break;
    case 5: x.hdr.src_port++; break;
    case 6: x.hdr.dest_port++; break;
    case 7: x.hdr.src_domain++; break;
    case 8: x.hdr.dest_domain++; break;
    case 9: x.hdr.opcode++; break;
    case 10: x.payload=NULL; break;
    case 11: x.payload_size--; break;
    case 12: x.payload_size++; break;
    case 13: return -EIO;
    case 14: return p->hdr.pkt_size-1;
    case 15:
        x.hdr.token=previous;
        r.status=6;
        feedback_graph_reply(a,&x);
        x.hdr.token=p->hdr.token;
        r.status=0;
        break;
    case 16: r.status=6; break;
    }
    previous=p->hdr.token;
    feedback_graph_reply(a,&x);
    r.status=!r.status;
    feedback_graph_reply(a,&x);
    return p->hdr.pkt_size;
}

static int send(struct q6apm *a, u32 op, int fault)
{
    struct gpr_pkt p={.hdr={.opcode=op,.pkt_size=48}};
    inject=fault;
    int ret=feedback_send_graph(a,&p);
    assert(!a->lock && !a->feedback_command);
    return ret;
}

int main(void)
{
    for (unsigned op=OPEN;op<=APM_CMD_GRAPH_CLOSE;op++) {
        for (int k=0;k<=16;k++) {
            struct q6apm a={.gdev=&a};
            assert(!send(&a,op,0));
            int rc=send(&a,op,k);
            bool refused=k==1 || k==16;
            bool ok=k==0 || k==15;
            assert(rc==(ok?0:refused?-EREMOTEIO:(k==13||k==14)?-EIO:-ETIMEDOUT));
            assert(a.feedback_failed==(!ok && (!refused || op>=APM_CMD_GRAPH_STOP)));
            int old=sent;
            if (a.feedback_failed) {
                assert(send(&a,OPEN,0)==-EIO && sent==old);
                assert(!send(&a,APM_CMD_GRAPH_STOP,0));
                assert(!send(&a,APM_CMD_GRAPH_CLOSE,0));
                assert(send(&a,START,0)==-EIO && sent==old+2);
            } else {
                assert(!send(&a,OPEN,0) && sent==old+1);
            }
        }
    }
    struct q6apm a={.gdev=&a};
    feedback_seq=FEEDBACK_GRAPH_TAG-11;
    assert(!send(&a,START,0));
    assert(send(&a,START,0)==-EOVERFLOW && a.feedback_failed);
    for (int i=0;i<4;i++) {
        assert(!send(&a,APM_CMD_GRAPH_STOP,0));
        assert(!send(&a,APM_CMD_GRAPH_CLOSE,0));
    }
    assert(feedback_seq==FEEDBACK_GRAPH_TAG-1);
    assert(send(&a,APM_CMD_GRAPH_CLOSE,0)==-EOVERFLOW);
}
"""
