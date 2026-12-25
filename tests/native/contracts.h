/* Variable outcomes must satisfy the underlying contract on every run. */
static char *expansion[2], *first_service, *random_check;

static void variable(const Command *c)
{
    const char *key=c->out_expected, *out=c->out;
    if (!strcmp(key,"?expansion")) {
        check_json(out,"json_extract(?1,'$.id')='walk' AND json_extract(?1,'$.expanded')=1 "
                       "AND json_extract(?1,'$.roll') BETWEEN 1 AND 6");
        size_t i=strstr(c->argv[2],"/Shore.sqlite")!=NULL;
        if (!expansion[i]) expansion[i]=strdup(out);
        CHECK(!strcmp(out,expansion[i]));
    } else if (!strcmp(key,"?random-check")) {
        check_json(out,"json_extract(?1,'$.roll') BETWEEN 1 AND 20 AND "
                       "json_extract(?1,'$.total')=json_extract(?1,'$.roll')+3");
        if (!random_check) random_check=strdup(out);
        CHECK(!strcmp(random_check,out));
    } else if (!strcmp(key,"?history")) {
        const char *entry=strstr(out,"concurrent  ");
        CHECK(entry && !strstr(entry+1,"concurrent  "));
    } else if (!strcmp(key,"?draw")) {
        check_json(out,
            "json_array_length(?1,'$.checks')=1 AND json_extract(?1,'$.checks[0].face') BETWEEN 1 AND 6 "
            "AND CASE WHEN json_extract(?1,'$.checks[0].face')=1 THEN "
            "json_array_length(?1,'$.checks[0].selected')=1 AND "
            "json_extract(?1,'$.checks[0].selected[0]') IN ('reed-a','reed-c') ELSE "
            "json_type(?1,'$.checks[0].group')='null' AND json_array_length(?1,'$.local')=0 END");
    } else if (!strcmp(key,"?session")) {
        CHECK(strstr(out,"Watch Officer holds position") && strstr(out,"Round 2") &&
              strstr(out,"9,4, initiative 19, 30 ft left"));
    } else if (!strcmp(key,"?lost-response")) {
        CHECK(c->pid>0);
    } else if (!strcmp(key,"?service")) {
        bool first=!strcmp(c->argv[4],"first");
        check_json(out,first ? "json_extract(?1,'$.id')='first'" : "json_extract(?1,'$.id')='second'");
        if (first) {
            if (!first_service) first_service=strdup(out);
            CHECK(!strcmp(out,first_service));
        }
    } else if (!strcmp(key,"?concurrent")) {
        CHECK(c->pid>0 && strstr(out,"concurrent  reed  perception"));
    } else fail("Unknown expectation %s",key);
}
static void check_pair(const Command *a,const Command *b)
{
    if (!strcmp(a->out_expected,"?concurrent")) {
        const char *x=a->out, *y=b->out;
        if (strlen(x)>strlen(y)) { const char *t=x; x=y; y=t; }
        size_t n=strlen(x);
        CHECK(n && x[n-1]=='\n' && !strncmp(x,y,n-1) && !strcmp(y+n-1," (replayed)\n"));
    }
    if (!strcmp(a->out_expected,"?service")) {
        char *json=format("[%s,%s]",a->out,b->out);
        check_json(json,"(SELECT group_concat(price)='0,10' FROM "
            "(SELECT json_extract(value,'$.service.chargedCp') AS price FROM json_each(?1) ORDER BY price))");
        free(json);
    }
}
