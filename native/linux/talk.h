// Between an extension, the web and what Linux runs for it.
#pragma once
#include "bytes.h"
#include <stdint.h>

#define MOST_CAME (4u << 20)
// All of it is written out for the program each time that it starts.
#define MOST_IN_ALL (16u << 20)
// A private file, at its beginning, for the input of a child. The caller closes it.
int bloodcast_input(const void *bytes, size_t len);
// The same request for an extension, without redirects. The four parts are URL, method, headers and body.
// A 2xx status means success, zero means the transfer failed.
typedef void (*Fetched)(Text *, int, void *);
void bloodcast_fetch_for(char *const parts[], size_t most, Fetched done, void *data);
// The same with a fifth part for what else is wanted, a line each. `refusal`: what a site says when it refuses, if that is short.
// `text`: what comes in other letters than UTF-8 is turned into that. `most N`: so many bytes may come to be kept in a file.
// `pin KEY`: a certificate that nobody vouches for is fine if this is the SHA-256 of its public key in Base64. For another one, or with
// `pin` alone, the answer is the certificate, with UNKNOWN_KEY for its code. `header NAME`: this header of the answer. `into N`: what comes is written to that open file, and `done` gets nothing of it. `done` finds those behind the bytes: `head` of them, lines of a name and a value. With files
// for a body the folder of the extension and four for each piece (sent.h) follow, `count` in all.
#define UNKNOWN_KEY 9495
typedef void (*Answered)(Text *body, size_t head, int code, void *data);
void bloodcast_ask_for(char *const parts[], size_t count, size_t most, Answered done, void *data);

typedef struct Tool Tool;
// With this for the first word it is Bloodcast itself that is started, for one of its own errands.
extern char bloodcast_itself[];
Tool *bloodcast_tool(int folder, const char *input, char **argv, Fetched done, void *data);
void bloodcast_cancel_tool(Tool *tool);
uint64_t bloodcast_follow_extension(int pid, int kept);
// In a process beside Bloodcast: becomes a tool that runs in the lock of an extension (locked.c).
bool bloodcast_tool_locked(void);
uint64_t bloodcast_locked(int folder, int kept, int in, char **argv, char **more);

uint64_t bloodcast_talk_open(void);
void bloodcast_talk_close(uint64_t talk);
void bloodcast_talk_end_all(void);
uint64_t bloodcast_talk_ready(uint64_t talk);
uint64_t bloodcast_talk_failed(uint64_t talk, uint64_t at);
uint64_t bloodcast_talk_read(uint64_t talk, uint64_t at, uint8_t *out, size_t cap);
void bloodcast_talk_redo(uint64_t talk, uint64_t at);
uint64_t bloodcast_talk_head(uint64_t talk, uint64_t at, uint8_t *out, size_t cap);
void bloodcast_talk_change(uint64_t talk, uint64_t at, const uint8_t *head, size_t head_len, const uint8_t *body, size_t len);
void bloodcast_talk_send(uint64_t talk, const uint8_t *bytes, size_t len);
void bloodcast_talk_fetch(uint64_t talk, const uint8_t *bytes, size_t len);
void bloodcast_talk_tool(uint64_t talk, const uint8_t *more, size_t more_len, const uint8_t *bytes, size_t len);
void bloodcast_talk_script(uint64_t talk, const uint8_t *bytes, size_t len);
void bloodcast_talk_line(uint64_t talk, const uint8_t *bytes, size_t len);
void bloodcast_talk_image(uint64_t talk, const uint8_t *bytes, size_t len);
uint64_t bloodcast_talk_start(uint64_t talk, const uint8_t *more, size_t more_len, const uint8_t *parts, size_t len, const uint8_t *facts, size_t facts_len);
