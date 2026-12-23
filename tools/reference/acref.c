// Assetto Corsa's telemetry, sampled for open-ac's reference harness (docs/REFERENCE.md): run in the game's Wine prefix
// beside it, it writes a CSV row for every new packet of the physics page (the game writes one each physics step), with
// what the graphics page says of where the car is. The pages' layout is the one the game's shared memory
// documentation and the community's readers give; only the parts read here are declared.
//
//     acref.exe <out.csv> <seconds> [<stop file>]
//
// It waits for the pages (up to five minutes), then logs until <seconds> have passed or <stop file> exists. The first
// lines (starting with '#') say the game's and the page's versions, the car, the track and the assists.
//
// Built with MinGW: x86_64-w64-mingw32-gcc -O2 -o acref.exe acref.c -lwinmm (tools/ac-reference.py builds it).
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#pragma pack(push, 4)
typedef struct {
    int packetId;
    float gas, brake, fuel;
    int gear, rpms;
    float steerAngle, speedKmh;
    float velocity[3], accG[3];
    float wheelSlip[4], wheelLoad[4], wheelsPressure[4], wheelAngularSpeed[4];
    float tyreWear[4], tyreDirtyLevel[4], tyreCoreTemperature[4], camberRAD[4], suspensionTravel[4];
    float drs, tc, heading, pitch, roll, cgHeight;
    float carDamage[5];
    int numberOfTyresOut, pitLimiterOn;
    float abs, kersCharge, kersInput;
    int autoShifterOn;
    float rideHeight[2];
    float turboBoost, ballast, airDensity, airTemp, roadTemp;
    float localAngularVel[3];
    float finalFF, performanceMeter;
    int engineBrake, ersRecoveryLevel, ersPowerLevel, ersHeatCharging, ersIsCharging;
    float kersCurrentKJ;
    int drsAvailable, drsEnabled;
    float brakeTemp[4];
    float clutch;
    float tyreTempI[4], tyreTempM[4], tyreTempO[4];
    int isAIControlled;
    float tyreContactPoint[4][3], tyreContactNormal[4][3], tyreContactHeading[4][3];
    float brakeBias;
    float localVelocity[3];
} Physics;

typedef struct {
    int packetId, status, session;
    wchar_t currentTime[15], lastTime[15], bestTime[15], split[15];
    int completedLaps, position, iCurrentTime, iLastTime, iBestTime;
    float sessionTimeLeft, distanceTraveled;
    int isInPit, currentSectorIndex, lastSectorTime, numberOfLaps;
    wchar_t tyreCompound[33];
    float replayTimeMultiplier, normalizedCarPosition, carCoordinates[3];
} Graphics;

typedef struct {
    wchar_t smVersion[15], acVersion[15];
    int numberOfSessions, numCars;
    wchar_t carModel[33], track[33], playerName[33], playerSurname[33], playerNick[33];
    int sectorCount;
    float maxTorque, maxPower;
    int maxRpm;
    float maxFuel, suspensionMaxTravel[4], tyreRadius[4], maxTurboBoost, deprecated1, deprecated2;
    int penaltiesEnabled;
    float aidFuelRate, aidTireRate, aidMechanicalDamage;
    int aidAllowTyreBlankets;
    float aidStability;
    int aidAutoClutch, aidAutoBlip, hasDRS, hasERS, hasKERS;
    float kersMaxJ;
    int engineBrakeSettingsCount, ersPowerControllerCount;
    float trackSPlineLength;
    wchar_t trackConfiguration[33];
} Static;
#pragma pack(pop)

static const void* open_page(const char* name, size_t size) {
    for (int i = 0; i < 600; ++i) {
        HANDLE h = OpenFileMappingA(FILE_MAP_READ, FALSE, name);
        if (h) return MapViewOfFile(h, FILE_MAP_READ, 0, 0, size);
        Sleep(500);
    }
    return NULL;
}

static void narrow(char* out, const wchar_t* in, int n) { // (the pages' names are ASCII)
    int i = 0;
    for (; i < n - 1 && in[i]; ++i) out[i] = in[i] < 128 && in[i] != ',' ? (char)in[i] : '_';
    out[i] = 0;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        fprintf(stderr, "acref.exe <out.csv> <seconds> [<stop file>]\n");
        return 2;
    }
    const Physics* p = open_page("Local\\acpmf_physics", sizeof(Physics));
    const Graphics* g = open_page("Local\\acpmf_graphics", sizeof(Graphics));
    const Static* st = open_page("Local\\acpmf_static", sizeof(Static));
    if (!p || !g || !st) {
        fprintf(stderr, "no telemetry pages\n");
        return 1;
    }
    FILE* f = fopen(argv[1], "w");
    if (!f) return 1;
    const char* stop = argc > 3 ? argv[3] : NULL;
    timeBeginPeriod(1);
    LARGE_INTEGER freq, start, now;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&start);
    const double seconds = atof(argv[2]);
    int header = 0, named = 0, last = -1;
    Physics a;
    for (long n = 0;; ++n) {
        QueryPerformanceCounter(&now);
        const double t = (double)(now.QuadPart - start.QuadPart) / (double)freq.QuadPart;
        if (t > seconds) break;
        if (stop && (n & 63) == 0 && GetFileAttributesA(stop) != INVALID_FILE_ATTRIBUTES) break;
        if (!header && st->smVersion[0]) {
            char sm[16], ver[16], car[34], track[34], layout[34];
            narrow(sm, st->smVersion, 16), narrow(ver, st->acVersion, 16), narrow(car, st->carModel, 34);
            narrow(track, st->track, 34), narrow(layout, st->trackConfiguration, 34);
            fprintf(f, "# ac %s, page %s\n# car %s\n# track %s %s\n", ver, sm, car, track, layout);
            FILETIME ft; // (the wall clock at t 0, for the Python app's log beside this one: tools/ac-reference.py)
            GetSystemTimeAsFileTime(&ft);
            const double unix_now = (double)(((unsigned long long)ft.dwHighDateTime << 32) | ft.dwLowDateTime) / 1e7 - 11644473600.0;
            QueryPerformanceCounter(&now);
            fprintf(f, "# epoch %.4f\n", unix_now - (double)(now.QuadPart - start.QuadPart) / (double)freq.QuadPart);
            fprintf(f, "# aids: stability %g, auto clutch %d, auto blip %d, tire rate %g, fuel rate %g, damage %g\n",
                    st->aidStability, st->aidAutoClutch, st->aidAutoBlip, st->aidTireRate, st->aidFuelRate,
                    st->aidMechanicalDamage);
            fprintf(f, "# max rpm %d, tyre radius %g %g %g %g\n", st->maxRpm, st->tyreRadius[0], st->tyreRadius[1],
                    st->tyreRadius[2], st->tyreRadius[3]);
            fprintf(f, "t,packet,status,gas,brake,clutch,steer,gear,rpm,speed_kmh,vx,vy,vz,lvx,lvy,lvz,wx,wy,wz,"
                       "gx,gy,gz,heading,pitch,roll,cg_height,ride_f,ride_r,boost,tc,abs,ff,x,y,z");
            static const char* per[] = {"slip", "load", "omega", "travel", "camber", "core", "press", "tempi", "tempm", "tempo", "wear", "dirt", "cpx", "cpy", "cpz"};
            for (int k = 0; k < 15; ++k)
                for (int w = 0; w < 4; ++w) fprintf(f, ",%s%d", per[k], w);
            fprintf(f, "\n");
            header = 1;
        }
        const int id = p->packetId;
        if (!header || id == last) {
            Sleep(1);
            continue;
        }
        memcpy(&a, p, sizeof a);
        if (a.packetId != id || p->packetId != id) continue; // (written while copied)
        last = id;
        if (!named && g->status == 2 && g->tyreCompound[0]) { // (empty until the session runs)
            char compound[34];
            narrow(compound, g->tyreCompound, 34);
            fprintf(f, "# tyres %s\n", compound);
            named = 1;
        }
        fprintf(f, "%.5f,%d,%d,%.4f,%.4f,%.4f,%.5f,%d,%d,%.4f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,"
                   "%.4f,%.4f,%.4f,%.6f,%.6f,%.6f,%.5f,%.5f,%.5f,%.4f,%.3f,%.3f,%.4f,%.4f,%.4f,%.4f",
                t, a.packetId, g->status, a.gas, a.brake, a.clutch, a.steerAngle, a.gear, a.rpms, a.speedKmh,
                a.velocity[0], a.velocity[1], a.velocity[2], a.localVelocity[0], a.localVelocity[1], a.localVelocity[2],
                a.localAngularVel[0], a.localAngularVel[1], a.localAngularVel[2], a.accG[0], a.accG[1], a.accG[2],
                a.heading, a.pitch, a.roll, a.cgHeight, a.rideHeight[0], a.rideHeight[1], a.turboBoost, a.tc, a.abs,
                a.finalFF, g->carCoordinates[0], g->carCoordinates[1], g->carCoordinates[2]);
        const float* per[] = {a.wheelSlip, a.wheelLoad, a.wheelAngularSpeed, a.suspensionTravel, a.camberRAD,
                              a.tyreCoreTemperature, a.wheelsPressure, a.tyreTempI, a.tyreTempM, a.tyreTempO,
                              a.tyreWear, a.tyreDirtyLevel};
        for (int k = 0; k < 12; ++k)
            for (int w = 0; w < 4; ++w) fprintf(f, ",%.5g", per[k][w]);
        for (int c = 0; c < 3; ++c)
            for (int w = 0; w < 4; ++w) fprintf(f, ",%.4f", a.tyreContactPoint[w][c]);
        fprintf(f, "\n");
        if ((id & 31) == 0) fflush(f);
    }
    fclose(f);
    timeEndPeriod(1);
    return 0;
}
