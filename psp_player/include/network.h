#ifndef NETWORK_H
#define NETWORK_H

int init_network(void);
int download_file(const char* url, char* buffer, int max_len);
int http_get_text(const char* url, char* buffer, int max_len);
int http_download_to(const char* url, const char* dest_path);
int file_exists(const char* path);
void url_encode(const char* in, char* out, int outsz);
int split_lines(char* text, char* items[], int max_items);
void build_url(const char* path, char* out, int outsz);

#endif