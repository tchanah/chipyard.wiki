#include <algorithm>
#include <arpa/inet.h>
#include <cstdlib>
#include <functional>
#include <omp.h>
#include <queue>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

//#define CAPTURE
// Uncomment to disable debug prints:
// #define IGNORE_PRINTF

#ifdef IGNORE_PRINTF
#define printf(fmt, ...) (0)
#endif

// param: link latency in cycles
// assuming 3.2 GHz, this number / 3.2 = link latency in ns
// e.g. setting this to 35000 gives you 35000/3.2 = 10937.5 ns latency
// IMPORTANT: this must be a multiple of 7
//
// THIS IS SET BY A COMMAND LINE ARGUMENT. DO NOT CHANGE IT HERE.
//#define LINKLATENCY 6405
int LINKLATENCY = 0;

// param: switching latency in cycles
// assuming 3.2 GHz, this number / 3.2 = switching latency in ns
//
// THIS IS SET BY A COMMAND LINE ARGUMENT. DO NOT CHANGE IT HERE.
int switchlat = 0;

#define SWITCHLATENCY (switchlat)

// param: numerator and denominator of bandwidth throttle
// Used to throttle outbound bandwidth from port
//
// THESE ARE SET BY A COMMAND LINE ARGUMENT. DO NOT CHANGE IT HERE.
int throttle_numer = 1;
int throttle_denom = 1;

// uncomment to use a limited output buffer size, OUTPUT_BUF_SIZE
//#define LIMITED_BUFSIZE

// size of output buffers, in # of flits
// only if LIMITED BUFSIZE is set
// TODO: expose in manager
#define OUTPUT_BUF_SIZE (131072L)

// pull in # clients config
#define NUMCLIENTSCONFIG
#include "switchconfig.h"
#undef NUMCLIENTSCONFIG

// DO NOT TOUCH
#define NUM_TOKENS (LINKLATENCY)
#define TOKENS_PER_BIGTOKEN (7)
#define BIGTOKEN_BYTES (64)
#define NUM_BIGTOKENS (NUM_TOKENS / TOKENS_PER_BIGTOKEN)
#define BUFSIZE_BYTES (NUM_BIGTOKENS * BIGTOKEN_BYTES)

// DO NOT TOUCH
#define SWITCHLAT_NUM_TOKENS (SWITCHLATENCY)
#define SWITCHLAT_NUM_BIGTOKENS (SWITCHLAT_NUM_TOKENS / TOKENS_PER_BIGTOKEN)
#define SWITCHLAT_BUFSIZE_BYTES (SWITCHLAT_NUM_BIGTOKENS * BIGTOKEN_BYTES)

uint64_t this_iter_cycles_start = 0;

// pull in mac2port array
#define MACPORTSCONFIG
#include "switchconfig.h"
#undef MACPORTSCONFIG

#include "baseport.h"
#include "flit.h"
#include "shmemport.h"
#include "socketport.h"
#include "sshport.h"
#include "udpport.h"

// TODO: replace these port mapping hacks with a mac -> port mapping,
// could be hardcoded

BasePort *ports[NUMPORTS];
static UdpPacketInjector *udp_injector = NULL;

static FILE *capture;

/* switch from input ports to output ports */
void do_fast_switching() {
#pragma omp parallel for
  for (int port = 0; port < NUMPORTS; port++) {
    ports[port]->setup_send_buf();
  }

// preprocess from raw input port to packets
#pragma omp parallel for
  for (int port = 0; port < NUMPORTS; port++) {
    BasePort *current_port = ports[port];
    uint8_t *input_port_buf = current_port->current_input_buf;

    for (int tokenno = 0; tokenno < NUM_TOKENS; tokenno++) {
      if (is_valid_flit(input_port_buf, tokenno)) {
        uint64_t flit = get_flit(input_port_buf, tokenno);

        switchpacket *sp;
        if (!(current_port->input_in_progress)) {
          sp = (switchpacket *)calloc(sizeof(switchpacket), 1);
          current_port->input_in_progress = sp;

          // here is where we inject switching latency. this is min port-to-port
          // latency
          sp->timestamp = this_iter_cycles_start + tokenno + SWITCHLATENCY;
          sp->sender = port;
        }
        sp = current_port->input_in_progress;

        sp->dat[sp->amtwritten++] = flit;
        if (is_last_flit(input_port_buf, tokenno)) {
          current_port->input_in_progress = NULL;
          if (current_port->push_input(sp)) {
            printf("packet timestamp: %ld, len: %ld, sender: %d\n",
                   this_iter_cycles_start + tokenno,
                   sp->amtwritten,
                   port);
          }
        }
      }
    }
  }

  // next do the switching. but this switching is just shuffling pointers,
  // so it should be fast. it has to be serial though...

  // NO PARALLEL!
  // shift pointers to output queues, but in order. basically.
  // until the input queues have no more complete packets
  // 1) find the next switchpacket with the lowest timestamp across all the
  // inputports 2) look at its mac, copy it into the right ports
  //          i) if it's a broadcast: sorry, you have to make N-1 copies of
  //          it... to put into the other queues

  struct tspacket {
    uint64_t timestamp;
    switchpacket *switchpack;

    bool operator<(const tspacket &o) const { return timestamp > o.timestamp; }
  };

  typedef struct tspacket tspacket;

  // TODO thread safe priority queue? could do in parallel?
  std::priority_queue<tspacket> pqueue;

  for (int i = 0; i < NUMPORTS; i++) {
    while (!(ports[i]->inputqueue.empty())) {
      switchpacket *sp = ports[i]->inputqueue.front();
      ports[i]->inputqueue.pop();
      pqueue.push(tspacket{sp->timestamp, sp});

#ifdef CAPTURE
      fputs("000", capture);
      for (int k = 0; k < sp->amtwritten; k++) {
        uint64_t flit = sp->dat[k];
        for (int j = (k > 0 ? 0 : 16); j < 64; j += 8) {
          fprintf(capture, " %02x", (flit >> j) & 0xff);
        }
      }
      fputc('\n', capture);
      fflush(capture);
#endif
    }
  }

  // next, put back into individual output queues
  while (!pqueue.empty()) {
    switchpacket *tsp = pqueue.top().switchpack;
    pqueue.pop();
    uint16_t send_to_port =
        get_port_from_flit(tsp->dat[0], 0 /* junk remove arg */);
    // printf("packet for port: %x\n", send_to_port);
    // printf("packet timestamp: %ld\n", tsp->timestamp);
    if (send_to_port == BROADCAST_ADJUSTED) {
#define ADDUPLINK (NUMUPLINKS > 0 ? 1 : 0)
      // this will only send broadcasts to the first (zeroeth) uplink.
      // on a switch receiving broadcast packet from an uplink, this should
      // automatically prevent switch from sending the broadcast to any uplink
      for (int i = 0; i < NUMDOWNLINKS + ADDUPLINK; i++) {
        if (i != tsp->sender) {
          switchpacket *tsp2 = (switchpacket *)malloc(sizeof(switchpacket));
          memcpy(tsp2, tsp, sizeof(switchpacket));
          ports[i]->outputqueue.push(tsp2);
        }
      }
      free(tsp);
    } else {
      // === DEBUG: Log ALL packets entering switch from FPGA nodes ===
      uint64_t flit0 = tsp->dat[0];
      uint64_t flit1 = tsp->dat[1];
      // Flit0: [Pad(2)][Dst(6)], Flit1: [Src(6)][Type(2)]
      // Extract dst MAC LSB and src MAC LSB for quick identification
      uint8_t dst_mac_lsb = (flit0 >> 56) & 0xFF;
      uint8_t src_mac_lsb = (flit1 >> 8) & 0xFF;  // Src MAC is in bytes 8-13
      
      // Extract FULL 16-byte metadata from Flit 2 and 3 (if available)
      // Metadata layout (16 bytes):
      //   Byte 0-1: CollID (uint16)
      //   Byte 2: Type
      //   Byte 3: Op
      //   Byte 4: Reserved0
      //   Byte 5: Reserved1 (Rank in Setup packets)
      //   Byte 6: MaxLevel
      //   Byte 7: CurLevel
      //   Byte 8-11: ChunkIndex (uint32)
      //   Byte 12-15: TotalChunks (uint32)
      uint16_t coll_id = 0;
      uint8_t coll_type = 0, op_code = 0, res0 = 0, res1 = 0, max_level = 0, cur_level = 0;
      uint32_t chunk_index = 0, total_chunks = 0;
      
      if (tsp->amtwritten > 2) {
          uint64_t meta_flit0 = tsp->dat[2];
          coll_id = meta_flit0 & 0xFFFF;
          coll_type = (meta_flit0 >> 16) & 0xFF;
          op_code = (meta_flit0 >> 24) & 0xFF;
          res0 = (meta_flit0 >> 32) & 0xFF;
          res1 = (meta_flit0 >> 40) & 0xFF;
          max_level = (meta_flit0 >> 48) & 0xFF;
          cur_level = (meta_flit0 >> 56) & 0xFF;
      }
      if (tsp->amtwritten > 3) {
          uint64_t meta_flit1 = tsp->dat[3];
          chunk_index = meta_flit1 & 0xFFFFFFFF;
          total_chunks = (meta_flit1 >> 32) & 0xFFFFFFFF;
      }
      
      fprintf(stdout, "[SWITCH-PKT] Sender=%d DstPort=%d DstMAC=0x%02x SrcMAC=0x%02x | CollID=0x%04x Type=0x%02x Op=0x%02x Res0=0x%02x Res1=0x%02x MaxLvl=%u CurLvl=%u Chunk=%u/%u Len=%ld\n",
              tsp->sender, send_to_port, dst_mac_lsb, src_mac_lsb,
              coll_id, coll_type, op_code, res0, res1, max_level, cur_level, chunk_index, total_chunks, tsp->amtwritten);
      // === END DEBUG ===
      
      bool intercepted = false;
      if (udp_injector) {
           intercepted = udp_injector->intercept_and_forward(tsp, send_to_port);
      }

      if (!intercepted) {
           ports[send_to_port]->outputqueue.push(tsp);
      } else {
           fprintf(stdout, "[SWITCH-DEBUG] Intercepted packet from Sender %d destined for Host (Port %d)\n", tsp->sender, send_to_port);
           free(tsp); // Dropped from simulation (forwarded to Host)
      }
    }
  }

  // finally in parallel, flush whatever we can to the output queues based on
  // timestamp

#pragma omp parallel for
  for (int port = 0; port < NUMPORTS; port++) {
    BasePort *thisport = ports[port];
    thisport->write_flits_to_output();
  }
}

static void simplify_frac(int n, int d, int *nn, int *dd) {
  int a = n, b = d;

  // compute GCD
  while (b > 0) {
    int t = b;
    b = a % b;
    a = t;
  }

  *nn = n / a;
  *dd = d / a;
}

int main(int argc, char *argv[]) {
  int bandwidth;

  if (argc < 4) {
    // if insufficient args, error out
    fprintf(stdout, "usage: ./switch LINKLATENCY SWITCHLATENCY BANDWIDTH\n");
    fprintf(stdout, "insufficient args provided\n.");
    fprintf(stdout,
            "LINKLATENCY and SWITCHLATENCY should be provided in cycles.\n");
    fprintf(stdout, "BANDWIDTH should be provided in Gbps\n");
    exit(1);
  }

  LINKLATENCY = atoi(argv[1]);
  switchlat = atoi(argv[2]);
  bandwidth = atoi(argv[3]);

  simplify_frac(bandwidth, 200, &throttle_numer, &throttle_denom);

  fprintf(stdout, "Using link latency: %d\n", LINKLATENCY);
  fprintf(stdout, "Using switching latency: %d\n", SWITCHLATENCY);
  fprintf(stdout, "BW throttle set to %d/%d\n", throttle_numer, throttle_denom);

  if ((LINKLATENCY % 7) != 0) {
    // if invalid link latency, error out.
    fprintf(stdout,
            "INVALID LINKLATENCY. Currently must be multiple of 7 cycles.\n");
    exit(1);
  }

  omp_set_num_threads(
      NUMPORTS); // we parallelize over ports, so max threads = # ports

#define PORTSETUPCONFIG
#include "switchconfig.h"
#undef PORTSETUPCONFIG

#ifdef CAPTURE
  capture = fopen("capture.txt", "w");
  if (capture == NULL) {
    fprintf(stderr, "failed to open capture file");
    exit(1);
  }
#endif

  // Initialize UDP Injector for external Gloo packets
  // Port 5684 matches UDP_MOD_PORT in pair.cc
  udp_injector = new UdpPacketInjector(5684);

  while (true) {

    // handle sends
#pragma omp parallel for
    for (int port = 0; port < NUMPORTS; port++) {
      ports[port]->send();
    }

    // handle receives. these are blocking per port
#pragma omp parallel for
    for (int port = 0; port < NUMPORTS; port++) {
      ports[port]->recv();
    }

#pragma omp parallel for
    for (int port = 0; port < NUMPORTS; port++) {
      ports[port]->tick_pre();
    }

    // Poll for external UDP packets and inject them
    // Must be done serially before do_fast_switching consumes the queues
    // Poll for external UDP packets and inject them
    // Must be done serially before do_fast_switching consumes the queues
    std::vector<std::pair<int, switchpacket*>> injected = udp_injector->poll();
    for (auto const& pair : injected) {
        int rank = pair.first;
        switchpacket* sp = pair.second;
        if (rank < NUMPORTS) {
             // === Detailed injection logging ===
             uint64_t flit0 = sp->dat[0];
             uint64_t flit1 = sp->dat[1];
             // Extract full MACs: Flit0 = [Pad(2)][Dst(6)], Flit1 = [Src(6)][Type(2)]
             // Dst MAC bytes 2-7 of flit0, Src MAC bytes 0-5 of flit1
             uint8_t dst_mac[6], src_mac[6];
             for(int i=0; i<6; i++) dst_mac[i] = (flit0 >> ((2+i)*8)) & 0xFF;
             for(int i=0; i<6; i++) src_mac[i] = (flit1 >> (i*8)) & 0xFF;
             
             // Extract metadata from Flit 2 and 3
             uint16_t coll_id = 0; uint8_t coll_type = 0, op_code = 0, max_level = 0, cur_level = 0;
             uint32_t chunk_index = 0, total_chunks = 0;
             if (sp->amtwritten > 2) {
                 uint64_t meta0 = sp->dat[2];
                 coll_id = meta0 & 0xFFFF;
                 coll_type = (meta0 >> 16) & 0xFF;
                 op_code = (meta0 >> 24) & 0xFF;
                 max_level = (meta0 >> 48) & 0xFF;
                 cur_level = (meta0 >> 56) & 0xFF;
             }
             if (sp->amtwritten > 3) {
                 uint64_t meta1 = sp->dat[3];
                 chunk_index = meta1 & 0xFFFFFFFF;
                 total_chunks = (meta1 >> 32) & 0xFFFFFFFF;
             }
             
             fprintf(stdout, "[INJECT] Rank=%d Len=%ld | DstMAC=%02x:%02x:%02x:%02x:%02x:%02x SrcMAC=%02x:%02x:%02x:%02x:%02x:%02x | CollID=0x%04x Op=0x%02x MaxLvl=%u CurLvl=%u Chunk=%u/%u\n",
                     rank, sp->amtwritten,
                     dst_mac[0], dst_mac[1], dst_mac[2], dst_mac[3], dst_mac[4], dst_mac[5],
                     src_mac[0], src_mac[1], src_mac[2], src_mac[3], src_mac[4], src_mac[5],
                     coll_id, op_code, max_level, cur_level, chunk_index, total_chunks);
             fflush(stdout);
             // === End detailed logging ===
             
             sp->timestamp = this_iter_cycles_start + SWITCHLATENCY; // Ensure timely delivery
             ports[rank]->outputqueue.push(sp);
        } else {
             fprintf(stdout, "[SWITCH-DEBUG] UDP Injector: DROPPING invalid rank %d\n", rank);
             free(sp);
        }
    }

    do_fast_switching();

    this_iter_cycles_start += LINKLATENCY; // keep track of time

    // some ports need to handle extra stuff after each iteration
    // e.g. shmem ports swapping shared buffers
#pragma omp parallel for
    for (int port = 0; port < NUMPORTS; port++) {
      ports[port]->tick();
    }
  }
}
