#pragma once
// A car put together for the tests (numbers of our own, in the range of a small road car): its data files. Its rods press
// its springs by what they carry, so that it rests at its design height.

#include <map>
#include <string>

inline std::map<std::string, std::string> small_car_files() {
    std::map<std::string, std::string> f;
    f["car.ini"] = "[BASIC]\nGRAPHICS_OFFSET=0,-0.5,0\nTOTALMASS=1000\nINERTIA=1.7,1.4,3.8\n[CONTROLS]\nSTEER_LOCK=450\nSTEER_RATIO=15\n";
    f["suspensions.ini"] = "[BASIC]\nWHEELBASE=2.4\nCG_LOCATION=0.6\n[ARB]\nFRONT=10000\nREAR=5000\n"
                           "[FRONT]\nTYPE=STRUT\nSTRUT_CAR=0.1,0.5,-0.05\nWBTYRE_BOTTOM=0.05,-0.1,0\n"
                           "BASEY=-0.25\nTRACK=1.45\nROD_LENGTH=0.08502\nSPRING_RATE=30000\nBUMP_STOP_RATE=80000\n"
                           "BUMPSTOP_UP=0.08\nBUMPSTOP_DN=0.12\nDAMP_BUMP=2500\nDAMP_REBOUND=3500\n"
                           "[REAR]\nTYPE=AXLE\nBASEY=-0.25\nTRACK=1.45\nROD_LENGTH=0.06278\nSPRING_RATE=25000\nBUMP_STOP_RATE=80000\n"
                           "BUMPSTOP_UP=0.08\nBUMPSTOP_DN=0.12\nDAMP_BUMP=2500\nDAMP_REBOUND=3500\n";
    const std::string tyre = "RADIUS=0.3\nWIDTH=0.2\nANGULAR_INERTIA=1.2\nRATE=220000\nDX_REF=1.1\nDY_REF=1.1\nFZ0=2500\n"
                             "LS_EXPX=0.85\nLS_EXPY=0.85\nFRICTION_LIMIT_ANGLE=8\nFALLOFF_LEVEL=0.85\nFALLOFF_SPEED=3\n";
    f["tyres.ini"] = "[COMPOUND_DEFAULT]\nINDEX=1\n[FRONT]\nNAME=Plain\n" + tyre + "[REAR]\nNAME=Plain\n" + tyre +
                     "[FRONT_1]\nNAME=Sticky\n" + tyre + "[REAR_1]\nNAME=Sticky\n" + tyre;
    f["engine.ini"] = "[HEADER]\nPOWER_CURVE=power.lut\n[ENGINE_DATA]\nINERTIA=0.12\nMINIMUM=900\nLIMITER=6500\n"
                      "[COAST_REF]\nRPM=6500\nTORQUE=40\n";
    f["power.lut"] = "0|100\n1000|120\n3000|160\n4500|170\n6000|150\n7000|120\n";
    f["drivetrain.ini"] = "[TRACTION]\nTYPE=FWD\n[GEARS]\nCOUNT=5\nGEAR_R=-3.3\nGEAR_1=3.5\nGEAR_2=2.1\nGEAR_3=1.4\n"
                          "GEAR_4=1.05\nGEAR_5=0.85\nFINAL=4.0\n[CLUTCH]\nMAX_TORQUE=300\n[AUTOCLUTCH]\nMIN_RPM=1300\nMAX_RPM=2200\n"
                          "[AUTO_SHIFTER]\nUP=6000\nDOWN=2500\n";
    f["brakes.ini"] = "[DATA]\nMAX_TORQUE=3000\nFRONT_SHARE=0.68\nHANDBRAKE_TORQUE=800\n";
    f["aero.ini"] = "[WING_0]\nNAME=BODY\nCHORD=1\nSPAN=2\nPOSITION=0,0.2,0\nLUT_AOA_CL=cl.lut\nCL_GAIN=1\nLUT_AOA_CD=cd.lut\n"
                    "CD_GAIN=1\nANGLE=0\n";
    f["cl.lut"] = "-10|0\n10|0\n";
    f["cd.lut"] = "-10|0.35\n10|0.35\n";
    return f;
}
