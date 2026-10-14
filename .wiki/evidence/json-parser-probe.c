#include <stdio.h>
#include <string.h>
#include <math.h>
#include "json_parse.h"
int main(void) {
 const char *cases[] = {"01", "1.", "1e999", "\"\\uD83D\\uDE00\"", "\"a\\u0000b\""};
 for (unsigned i=0; i<sizeof(cases)/sizeof(cases[0]); i++) {
  char err[256]={0}; struct json_value *v=json_parse(cases[i],err,sizeof(err));
  printf("%s => %s",cases[i],v ? "ACCEPTED" : "REJECTED");
  if(v && v->type==JSON_NUMBER)printf(" finite=%d",isfinite(v->number));
  if(v && v->type==JSON_STRING){printf(" strlen=%zu bytes=",strlen(v->string));for(size_t j=0;j<strlen(v->string);j++)printf("%02x",(unsigned char)v->string[j]);}
  printf("\n"); json_free(v);
 }
}
