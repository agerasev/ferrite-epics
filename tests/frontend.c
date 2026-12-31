#include <stdbool.h>
#include <string.h>

#include <aaiRecord.h>
#include <aaoRecord.h>
#include <aiRecord.h>
#include <alarm.h>
#include <aoRecord.h>
#include <biRecord.h>
#include <boRecord.h>
#include <epicsUnitTest.h>
#include <longinRecord.h>
#include <longoutRecord.h>
#include <lsiRecord.h>
#include <lsoRecord.h>
#include <mbbiDirectRecord.h>
#include <mbboDirectRecord.h>
#include <stringinRecord.h>
#include <stringoutRecord.h>
#include <waveformRecord.h>

#include "_record.h"

// All Ferrite DSETs have a read or write routine immediately after the common entries.
typedef struct {
    dset common;
    DEVSUPFUN process;
} Device;

#define HANDLER(name) pvar_dset_##name##_record_handler
extern dset *HANDLER(ai), *HANDLER(ao), *HANDLER(bi), *HANDLER(bo), *HANDLER(mbbi_direct), *HANDLER(mbbo_direct);
extern dset *HANDLER(longin), *HANDLER(longout), *HANDLER(stringin), *HANDLER(stringout), *HANDLER(lsi), *HANDLER(lso);
extern dset *HANDLER(aai), *HANDLER(aao), *HANDLER(waveform);

// Capture calls to the Rust backend and EPICS scheduler. Tests drive both passes directly.
static FerVar *registered, *active;
static epicsCallback *pending;
static IOSCANPVT requested;

void fer_var_init(FerVar *var) {
    registered = var;
}

void fer_var_proc_begin(FerVar *var) {
    if (active)
        testAbort("Unexpected second begin for %s", fer_var_name(var));
    active = var;
}

void fer_var_proc_end(FerVar *var) {
    if (active != var)
        testAbort("Unexpected completion for %s", fer_var_name(var));
    active = NULL;
}

int callbackRequest(epicsCallback *callback) {
    if (pending)
        testAbort("Unexpected second callback");
    pending = callback;
    return 0;
}

void scanIoInit(IOSCANPVT *list) {
    *list = (IOSCANPVT)&requested;
}

unsigned scanIoRequest(IOSCANPVT list) {
    requested = list;
    return 1;
}

static FerVar *init(void *record, dset *device, FerVarType type, size_t capacity) {
    dbCommon *rec = record;
    rec->dset = device;
    rec->udf = true;
    registered = NULL;
    if (device->init_record(rec) || registered != (FerVar *)rec)
        testAbort("Could not register %s", rec->name);
    FerVarInfo info = fer_var_info(registered);
    testOk(info.type == type && info.max_len == capacity, "%s type and capacity", rec->name);
    return registered;
}

static void begin(FerVar *var, long expected) {
    dbCommon *rec = (dbCommon *)var;
    long status = ((Device *)rec->dset)->process(rec);
    testOk(status == expected && rec->pact && active == var, "%s processing began", rec->name);
}

static void finish(FerVar *var, long expected, const char *error) {
    dbCommon *rec = (dbCommon *)var;
    FerVarStatus status = error ? FER_VAR_STATUS_ERROR : FER_VAR_STATUS_OK;
    fer_var_commit(var, status, error, error ? strlen(error) : 0);
    if (!pending || pending->user != rec)
        testAbort("Missing completion callback for %s", rec->name);
    pending = NULL;
    long result = ((Device *)rec->dset)->process(rec);
    testOk(result == expected && !rec->pact && !active, "%s processing completed", rec->name);
    fer_epics_record_deinit(rec);
}

static void test_array_layout(void) {
    // Rust views the value as a repr(C) length followed by aligned elements.
    const struct {
        menuFtype ftvl;
        FerVarType type;
        size_t size;
        size_t alignment;
    } types[] = {
        {menuFtypeCHAR, FER_VAR_TYPE_I8, sizeof(int8_t), _Alignof(int8_t)},
        {menuFtypeUCHAR, FER_VAR_TYPE_U8, sizeof(uint8_t), _Alignof(uint8_t)},
        {menuFtypeSHORT, FER_VAR_TYPE_I16, sizeof(int16_t), _Alignof(int16_t)},
        {menuFtypeUSHORT, FER_VAR_TYPE_U16, sizeof(uint16_t), _Alignof(uint16_t)},
        {menuFtypeLONG, FER_VAR_TYPE_I32, sizeof(int32_t), _Alignof(int32_t)},
        {menuFtypeULONG, FER_VAR_TYPE_U32, sizeof(uint32_t), _Alignof(uint32_t)},
        {menuFtypeINT64, FER_VAR_TYPE_I64, sizeof(int64_t), _Alignof(int64_t)},
        {menuFtypeUINT64, FER_VAR_TYPE_U64, sizeof(uint64_t), _Alignof(uint64_t)},
        {menuFtypeFLOAT, FER_VAR_TYPE_F32, sizeof(float), _Alignof(float)},
        {menuFtypeDOUBLE, FER_VAR_TYPE_F64, sizeof(double), _Alignof(double)},
    };
    for (size_t i = 0; i < NELEMENTS(types); ++i) {
        FerVarType type = fer_epics_convert_type(types[i].ftvl);
        FerEpicsVar *var = fer_epics_var_create((FerVarInfo){type, 2});
        size_t *len = fer_epics_var_value_len(var);
        size_t alignment = types[i].alignment;
        size_t offset = (sizeof(size_t) + alignment - 1) / alignment * alignment;
        testOk(
            type == types[i].type && fer_epics_type_size(type) == types[i].size && fer_epics_type_align(type) == alignment,
            "FTVL %d has the expected type, size and alignment",
            types[i].ftvl);
        testOk(
            len == (size_t *)var->value && *len == 0 && fer_epics_var_value_data(var) == (char *)var->value + offset,
            "FTVL %d has the expected array layout",
            types[i].ftvl);
        fer_epics_var_destroy(var);
    }
}

static void test_scalars(void) {
    aiRecord ai = {.name = "ai", .val = 1.25};
    aoRecord ao = {.name = "ao", .val = -3.5};
    biRecord bi = {.name = "bi", .val = 1};
    boRecord bo = {.name = "bo", .val = 1};
    mbbiDirectRecord mbbi = {.name = "mbbiDirect", .val = -1};
    mbboDirectRecord mbbo = {.name = "mbboDirect", .val = 0x7fff0005};
    longinRecord li = {.name = "longin", .val = -1024};
    longoutRecord lo = {.name = "longout", .val = 42};
    const struct {
        void *record;
        void *value;
        dset *device;
        FerVarType type;
        long status; // 2 tells EPICS to skip raw-to-engineering conversion.
    } cases[] = {
        {&ai, &ai.val, HANDLER(ai), FER_VAR_TYPE_F64, 2},
        {&ao, &ao.val, HANDLER(ao), FER_VAR_TYPE_F64, 2},
        {&bi, &bi.val, HANDLER(bi), FER_VAR_TYPE_U16, 2},
        {&bo, &bo.val, HANDLER(bo), FER_VAR_TYPE_U16, 2},
        {&mbbi, &mbbi.val, HANDLER(mbbi_direct), FER_VAR_TYPE_U32, 2},
        {&mbbo, &mbbo.val, HANDLER(mbbo_direct), FER_VAR_TYPE_U32, 2},
        {&li, &li.val, HANDLER(longin), FER_VAR_TYPE_I32, 0},
        {&lo, &lo.val, HANDLER(longout), FER_VAR_TYPE_I32, 0},
    };
    for (size_t i = 0; i < NELEMENTS(cases); ++i) {
        dbCommon *rec = cases[i].record;
        FerVar *var = init(rec, cases[i].device, cases[i].type, 0);
        begin(var, cases[i].status);
        size_t size = fer_epics_type_size(cases[i].type);
        void *data = fer_var_value_data(var);
        testOk(!fer_var_value_len(var) && data == (void *)fer_var_value(var), "%s scalar layout", rec->name);
        testOk(!memcmp(data, cases[i].value, size), "%s stores VAL", rec->name);
        memset(data, 0, size);
        finish(var, cases[i].status, NULL);
        testOk(!rec->udf && !memcmp(cases[i].value, &(uint64_t){0}, size), "%s loads VAL", rec->name);
    }
}

static void test_requests_and_alarm(void) {
    longinRecord rec = {.name = "count"};
    FerVar *var = init(&rec, HANDLER(longin), FER_VAR_TYPE_I32, 0);
    fer_var_request(var);
    testOk1(pending && pending->user == &rec);
    pending = NULL;

    IOSCANPVT list = NULL;
    testOk1(rec.dset->get_ioint_info(0, &rec, &list) == 0);
    fer_var_request(var);
    testOk1(list && requested == list && !pending);

    begin(var, 0);
    *(epicsInt32 *)fer_var_value_data(var) = -12;
    finish(var, 1, "Rejected @ 50%%");
    testOk1(rec.val == -12 && !rec.udf);
    testOk1(rec.nsta == COMM_ALARM && rec.nsev == INVALID_ALARM);
    testOk1(strcmp(rec.namsg, "Rejected @ 50%%") == 0);
}

static void test_overwrite(void) {
    double values[] = {1, 2, 3};
    aaoRecord rec = {.name = "aao", .ftvl = menuFtypeDOUBLE, .bptr = values, .nelm = 3, .nord = 3};
    FerVar *var = init(&rec, HANDLER(aao), FER_VAR_TYPE_F64, 3);
    begin(var, 0);

    // A second put updates the live record while the backend still sees the first.
    rec.putf = rec.rpro = true;
    values[0] = 8;
    rec.nord = 1;
    testOk1(*fer_var_value_len(var) == 3);
    testOk1(!memcmp(fer_var_value_data(var), (double[]){1, 2, 3}, sizeof(values)));
    finish(var, 0, NULL);
    testOk1(rec.nord == 1 && values[0] == 8);
}

static void test_arrays(void) {
    epicsInt32 value = -17;
    aaiRecord in = {.name = "aai", .ftvl = menuFtypeLONG, .bptr = &value, .nelm = 1, .nord = 1};
    FerVar *var = init(&in, HANDLER(aai), FER_VAR_TYPE_I32, 1);
    begin(var, 0);
    testOk1(*fer_var_value_len(var) == 1 && *(epicsInt32 *)fer_var_value_data(var) == -17);
    *fer_var_value_len(var) = 0;
    finish(var, 0, NULL);
    testOk1(in.nord == 0);

    epicsUInt16 values[4] = {0};
    const epicsUInt16 samples[] = {0, 1, 65535, 8};
    waveformRecord wave = {.name = "waveform", .ftvl = menuFtypeUSHORT, .bptr = values, .nelm = 4};
    var = init(&wave, HANDLER(waveform), FER_VAR_TYPE_U16, 4);
    begin(var, 0);
    testOk1(*fer_var_value_len(var) == 0);
    memcpy(fer_var_value_data(var), samples, sizeof(samples));
    *fer_var_value_len(var) = NELEMENTS(samples);
    finish(var, 0, NULL);
    testOk1(wave.nord == 4 && !memcmp(values, samples, sizeof(samples)));
}

static void test_strings(void) {
    stringoutRecord out = {.name = "stringout", .val = "start"};
    FerVar *var = init(&out, HANDLER(stringout), FER_VAR_TYPE_U8, 39);
    begin(var, 0);
    testOk1(*fer_var_value_len(var) == 5 && !memcmp(fer_var_value_data(var), "start", 5));
    *fer_var_value_len(var) = 0;
    finish(var, 0, NULL);
    testOk1(out.val[0] == '\0');

    stringinRecord in = {.name = "stringin"};
    var = init(&in, HANDLER(stringin), FER_VAR_TYPE_U8, 39);
    begin(var, 0);
    memset(fer_var_value_data(var), 'x', 39);
    *fer_var_value_len(var) = 39;
    finish(var, 0, NULL);
    testOk1(in.val[38] == 'x' && in.val[39] == '\0');
}

static void test_long_strings(void) {
    // Unlike stringin/stringout, lsi/lso count the trailing NUL.
    char text[] = "Long string that exceeds the short record's capacity";
    lsoRecord out = {.name = "lso", .val = text, .sizv = sizeof(text), .len = sizeof(text)};
    FerVar *var = init(&out, HANDLER(lso), FER_VAR_TYPE_U8, sizeof(text));
    begin(var, 0);
    testOk1(*fer_var_value_len(var) == sizeof(text) && !memcmp(fer_var_value_data(var), text, sizeof(text)));
    finish(var, 0, NULL);

    char buf[64] = {0};
    lsiRecord in = {.name = "lsi", .val = buf, .sizv = sizeof(buf)};
    var = init(&in, HANDLER(lsi), FER_VAR_TYPE_U8, sizeof(buf));
    begin(var, 0);
    memcpy(fer_var_value_data(var), text, sizeof(text));
    *fer_var_value_len(var) = sizeof(text);
    finish(var, 0, NULL);
    testOk1(in.len == sizeof(text) && !memcmp(buf, text, sizeof(text)));
}

int main(void) {
    testPlan(110);
    test_array_layout();
    test_scalars();
    test_requests_and_alarm();
    test_overwrite();
    test_arrays();
    test_strings();
    test_long_strings();
    return testDone();
}
