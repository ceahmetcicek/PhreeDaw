// Factory presets for the stock audio effects. A preset is the same
// "id=value\n" text an insert stores; the ids and ranges come from each
// module's own ModuleType (third_party/phly_core/*Module.cpp), and any
// parameter a preset leaves out keeps its default.
#include "EffectPresets.h"

#include <map>
#include <utility>

namespace phree::m3
{

namespace
{
    std::map<std::string, std::vector<EffectPreset>> buildBanks()
    {
        std::map<std::string, std::vector<EffectPreset>> banks;

        //--- Chorus ---------------------------------------------------------------
        banks["chorus"] = {
            { "Slow Wide",     "rate=0.25\ndepth=60\nvoices=1\nspread=90\nmix=45\noutput=0\n" },
            { "Lush",          "rate=0.5\ndepth=75\nvoices=2\nspread=100\nmix=55\noutput=-1\n" },
            { "Subtle",        "rate=0.8\ndepth=25\nvoices=0\nspread=40\nmix=30\noutput=0\n" },
            { "Fast Shimmer",  "rate=1.8\ndepth=55\nvoices=2\nspread=85\nmix=50\noutput=-1.5\n" },
            { "Mono Thick",    "rate=0.35\ndepth=70\nvoices=1\nspread=0\nmix=60\noutput=0\n" },
            { "String Glue",   "rate=0.6\ndepth=40\nvoices=1\nspread=70\nmix=35\noutput=-0.5\n" },
            { "Classic III",   "rate=0.4\ndepth=50\nvoices=2\nspread=75\nmix=40\noutput=0\n" },
            { "Wide Doubler",  "rate=0.12\ndepth=20\nvoices=1\nspread=100\nmix=22\noutput=0\n" },
            { "Leslie Spin",   "rate=2.4\ndepth=85\nvoices=1\nspread=65\nmix=45\noutput=-1\n" },
            { "Gentle Gloss",  "rate=0.3\ndepth=15\nvoices=0\nspread=50\nmix=18\noutput=0\n" }
        };

        //--- Comp -----------------------------------------------------------------
        banks["comp"] = {
            { "Drum Smash",    "threshold=-28\nratio=8\nattack=3\nrelease=80\nmakeup=6\n" },
            { "Vocal Level",   "threshold=-22\nratio=3\nattack=12\nrelease=140\nmakeup=3\n" },
            { "Bass Tame",     "threshold=-20\nratio=4\nattack=20\nrelease=180\nmakeup=2\n" },
            { "Glue Bus",      "threshold=-16\nratio=2\nattack=30\nrelease=300\nmakeup=1.5\n" },
            { "Gentle Peak",   "threshold=-12\nratio=1.5\nattack=15\nrelease=200\nmakeup=1\n" },
            { "Fast Catch",      "threshold=-30\nratio=12\nattack=0.5\nrelease=60\nmakeup=8\n" },
            { "Kick Punch",      "threshold=-16\nratio=4\nattack=15\nrelease=120\nmakeup=2\n" },
            { "Snare Crack",     "threshold=-18\nratio=6\nattack=5\nrelease=100\nmakeup=3\n" },
            { "Parallel Squash", "threshold=-38\nratio=12\nattack=5\nrelease=150\nmakeup=9\n" },
            { "Acoustic Guitar", "threshold=-24\nratio=2.5\nattack=8\nrelease=90\nmakeup=2\n" }
        };

        //--- Crush ----------------------------------------------------------------
        banks["crush"] = {
            { "8-Bit Lead",    "drive=6\nbits=8\nrate=22000\ntone=8000\nmix=70\noutput=-3\n" },
            { "Phone",         "drive=12\nbits=6\nrate=8000\ntone=3000\nmix=90\noutput=-4\n" },
            { "Lo-Fi Beds",    "drive=3\nbits=10\nrate=16000\ntone=5000\nmix=45\noutput=-1\n" },
            { "Crushed Drum",  "drive=9\nbits=5\nrate=12000\ntone=10000\nmix=80\noutput=-3.5\n" },
            { "Digital Dust",  "drive=4\nbits=12\nrate=32000\ntone=14000\nmix=30\noutput=-1\n" },
            { "Radio",         "drive=15\nbits=4\nrate=6000\ntone=4000\nmix=100\noutput=-5\n" },
            { "Sample Hold",   "drive=8\nbits=3\nrate=4000\ntone=7000\nmix=65\noutput=-4\n" },
            { "Digital Tear",  "drive=10\nbits=7\nrate=9000\ntone=11000\nmix=75\noutput=-3\n" },
            { "NES Bass",      "drive=7\nbits=6\nrate=14000\ntone=2500\nmix=80\noutput=-3\n" },
            { "Ghost Bits",    "drive=2\nbits=14\nrate=30000\ntone=16000\nmix=35\noutput=-1\n" }
        };

        //--- De-esser -------------------------------------------------------------
        banks["deesser"] = {
            { "Vocal Soft",    "frequency=6500\nthreshold=-30\nrange=8\nattack=1\nrelease=80\noutput=0\n" },
            { "Vocal Strong",  "frequency=6000\nthreshold=-34\nrange=16\nattack=0.5\nrelease=60\noutput=0\n" },
            { "Female Vocal",  "frequency=8000\nthreshold=-32\nrange=12\nattack=1\nrelease=90\noutput=0\n" },
            { "Male Vocal",    "frequency=5000\nthreshold=-28\nrange=10\nattack=2\nrelease=120\noutput=0\n" },
            { "Cymbal Tame",   "frequency=9000\nthreshold=-26\nrange=6\nattack=1\nrelease=50\noutput=0\n" },
            { "Podcast",       "frequency=7000\nthreshold=-36\nrange=14\nattack=1\nrelease=70\noutput=1\n" },
            { "Rap Vocal",     "frequency=5200\nthreshold=-30\nrange=12\nattack=0.5\nrelease=40\noutput=0\n" },
            { "Choir Rattle",  "frequency=7400\nthreshold=-28\nrange=8\nattack=2\nrelease=140\noutput=0\n" },
            { "Acoustic S",    "frequency=6800\nthreshold=-26\nrange=7\nattack=1.5\nrelease=100\noutput=0\n" },
            { "Lead Sizzle",   "frequency=9500\nthreshold=-33\nrange=15\nattack=0.5\nrelease=50\noutput=0\n" }
        };

        //--- Delay ----------------------------------------------------------------
        banks["delay"] = {
            { "Slap Back",     "time=110\nfeedback=12\nmix=25\nlowcut=200\nhighcut=8000\npingpong=0\n" },
            { "Quarter Ping",  "time=500\nfeedback=40\nmix=30\nlowcut=150\nhighcut=7000\npingpong=1\n" },
            { "Dub Long",      "time=750\nfeedback=72\nmix=35\nlowcut=120\nhighcut=4000\npingpong=1\n" },
            { "Tape Echo",     "time=380\nfeedback=55\nmix=28\nlowcut=90\nhighcut=5000\npingpong=0\n" },
            { "Short Room",    "time=60\nfeedback=20\nmix=18\nlowcut=300\nhighcut=10000\npingpong=0\n" },
            { "Wide Bounce",    "time=280\nfeedback=48\nmix=32\nlowcut=200\nhighcut=9000\npingpong=1\n" },
            { "Dotted Eighth",  "time=375\nfeedback=35\nmix=28\nlowcut=300\nhighcut=6000\npingpong=0\n" },
            { "Double Slap",    "time=95\nfeedback=8\nmix=22\nlowcut=250\nhighcut=9000\npingpong=0\n" },
            { "Dub Throw",      "time=620\nfeedback=78\nmix=32\nlowcut=100\nhighcut=3500\npingpong=0\n" },
            { "Ping Pong Wide", "time=440\nfeedback=52\nmix=34\nlowcut=180\nhighcut=8500\npingpong=1\n" }
        };

        //--- Drive ----------------------------------------------------------------
        banks["drive"] = {
            { "Tube Warm",     "drive=8\ncharacter=0\ntone=-15\nmix=100\noutput=-2\n" },
            { "Tape Saturate", "drive=5\ncharacter=1\ntone=-5\nmix=100\noutput=-1\n" },
            { "Hard Clip",     "drive=14\ncharacter=2\ntone=10\nmix=80\noutput=-3\n" },
            { "Bass Grit",     "drive=10\ncharacter=0\ntone=-40\nmix=60\noutput=-2\n" },
            { "Vocal Bite",    "drive=6\ncharacter=2\ntone=25\nmix=45\noutput=-1\n" },
            { "Drum Crunch",   "drive=12\ncharacter=1\ntone=15\nmix=70\noutput=-2.5\n" },
            { "Console Warm",  "drive=2\ncharacter=1\ntone=-10\nmix=100\noutput=0\n" },
            { "Soft Clip",     "drive=3\ncharacter=2\ntone=0\nmix=50\noutput=-1\n" },
            { "Guitar Amp",    "drive=16\ncharacter=0\ntone=5\nmix=100\noutput=-4\n" },
            { "Fuzz Lead",     "drive=20\ncharacter=2\ntone=20\nmix=100\noutput=-6\n" }
        };

        //--- EQ3 ------------------------------------------------------------------
        banks["eq3"] = {
            { "Bass Lift",     "low=3\nmid=0\nhigh=1\nlowfreq=80\nmidfreq=1000\nhighfreq=8000\n" },
            { "Mid Cut",       "low=0\nmid=-3\nhigh=1.5\nlowfreq=120\nmidfreq=1200\nhighfreq=8000\n" },
            { "Air",           "low=0\nmid=0\nhigh=3\nlowfreq=120\nmidfreq=1000\nhighfreq=10000\n" },
            { "Warm",          "low=1.5\nmid=1\nhigh=-1.5\nlowfreq=120\nmidfreq=600\nhighfreq=6000\n" },
            { "Telephone",     "low=-12\nmid=6\nhigh=-12\nlowfreq=300\nmidfreq=2000\nhighfreq=6000\n" },
            { "Flat Tilt",     "low=2\nmid=0\nhigh=-2\nlowfreq=100\nmidfreq=1000\nhighfreq=8000\n" },
            { "Vocal Presence", "low=-2\nmid=3\nhigh=2\nlowfreq=100\nmidfreq=3000\nhighfreq=9000\n" },
            { "Kick Weight",   "low=4\nmid=-2\nhigh=0\nlowfreq=60\nmidfreq=400\nhighfreq=8000\n" },
            { "Mud Cut",       "low=-1\nmid=-4\nhigh=1.5\nlowfreq=120\nmidfreq=350\nhighfreq=8000\n" },
            { "Air Lift",      "low=0\nmid=0\nhigh=4\nlowfreq=100\nmidfreq=1000\nhighfreq=12000\n" }
        };

        //--- EQ8 ------------------------------------------------------------------
        banks["eq8"] = {
            { "Low Cut 80",    "b1on=1\nb1type=0\nb1freq=80\nb1q=0.7\nb1slope=1\noutput=0\n" },
            { "High Cut 12k",  "b1on=1\nb1type=5\nb1freq=12000\nb1q=0.7\nb1slope=1\noutput=0\n" },
            { "Telephone",     "b1on=1\nb1type=0\nb1freq=300\nb1q=0.7\n"
                               "b2on=1\nb2type=5\nb2freq=3400\nb2q=0.7\n"
                               "b3on=1\nb3type=2\nb3freq=1800\nb3gain=6\nb3q=1.5\noutput=0\n" },
            { "Presence",      "b1on=1\nb1type=2\nb1freq=3000\nb1gain=3\nb1q=1\noutput=0\n" },
            { "Mud Cut",       "b1on=1\nb1type=2\nb1freq=300\nb1gain=-4\nb1q=1.2\noutput=0\n" },
            { "Air Shelf",     "b1on=1\nb1type=4\nb1freq=9000\nb1gain=3\nb1q=0.7\noutput=0\n" },
            { "Vocal Presence", "b1on=1\nb1type=2\nb1freq=3000\nb1gain=3\nb1q=1\nb1slope=1\n"
                                "b2on=1\nb2type=4\nb2freq=11000\nb2gain=2\nb2q=0.7\nb2slope=1\noutput=0\n" },
            { "Kick Weight",   "b1on=1\nb1type=1\nb1freq=80\nb1gain=4\nb1q=0.7\nb1slope=1\n"
                                "b2on=1\nb2type=2\nb2freq=350\nb2gain=-3\nb2q=1.2\nb2slope=1\noutput=0\n" },
            { "Boxy Cut",      "b1on=1\nb1type=2\nb1freq=450\nb1gain=-5\nb1q=1.4\nb1slope=1\noutput=0\n" },
            { "Air Lift",      "b1on=1\nb1type=4\nb1freq=12000\nb1gain=4\nb1q=0.7\nb1slope=1\noutput=0\n" }
        };

        //--- Filter ---------------------------------------------------------------
        banks["filter"] = {
            { "Low Pass 800",  "cutoff=800\nresonance=10\nmode=0\n" },
            { "Low Pass 3k",   "cutoff=3000\nresonance=15\nmode=0\n" },
            { "High Pass 120", "cutoff=120\nresonance=8\nmode=1\n" },
            { "Telephone",     "cutoff=1800\nresonance=25\nmode=0\n" },
            { "Resonant Sweep", "cutoff=600\nresonance=65\nmode=0\n" },
            { "Thin Vox",       "cutoff=300\nresonance=5\nmode=1\n" },
            { "Low Pass 1.2k", "cutoff=1200\nresonance=18\nmode=0\n" },
            { "High Pass 45",   "cutoff=45\nresonance=6\nmode=1\n" },
            { "Vocal Low Cut",  "cutoff=90\nresonance=10\nmode=1\n" },
            { "Air Band",       "cutoff=6000\nresonance=15\nmode=1\n" }
        };

        //--- Flanger --------------------------------------------------------------
        banks["flanger"] = {
            { "Jet",           "rate=0.15\ndepth=85\ndelay=1.2\nfeedback=75\nspread=80\nmix=60\noutput=-2\n" },
            { "Slow Sweep",    "rate=0.08\ndepth=70\ndelay=3\nfeedback=50\nspread=60\nmix=45\noutput=0\n" },
            { "Subtle Comb",   "rate=0.3\ndepth=35\ndelay=2\nfeedback=20\nspread=40\nmix=30\noutput=0\n" },
            { "Metallic",      "rate=0.6\ndepth=95\ndelay=0.6\nfeedback=85\nspread=90\nmix=55\noutput=-3\n" },
            { "Stereo Wide",   "rate=0.2\ndepth=60\ndelay=4\nfeedback=30\nspread=100\nmix=50\noutput=0\n" },
            { "Feedback Drone", "rate=0.05\ndepth=100\ndelay=8\nfeedback=90\nspread=70\nmix=70\noutput=-3\n" },
            { "Guitar Jet",     "rate=0.9\ndepth=90\ndelay=1\nfeedback=65\nspread=50\nmix=55\noutput=-2\n" },
            { "Vocal Flange",   "rate=0.35\ndepth=45\ndelay=2.5\nfeedback=25\nspread=70\nmix=30\noutput=0\n" },
            { "Negative Comb",  "rate=0.2\ndepth=70\ndelay=5\nfeedback=-60\nspread=80\nmix=45\noutput=-1\n" },
            { "Drum Wash",      "rate=0.12\ndepth=60\ndelay=6\nfeedback=40\nspread=100\nmix=35\noutput=0\n" }
        };

        //--- Gate -----------------------------------------------------------------
        banks["gate"] = {
            { "Drum Tight",    "threshold=-30\nrange=-60\nattack=0.2\nhold=20\nrelease=80\noutput=0\n" },
            { "Vocal Clean",   "threshold=-42\nrange=-30\nattack=2\nhold=60\nrelease=180\noutput=0\n" },
            { "Ambience Cut",  "threshold=-50\nrange=-70\nattack=5\nhold=100\nrelease=400\noutput=0\n" },
            { "Sidechain Kick", "threshold=-24\nrange=-80\nattack=0.1\nhold=0\nrelease=50\nsidechain=120\noutput=0\n" },
            { "Noise Floor",   "threshold=-55\nrange=-80\nattack=0.5\nhold=30\nrelease=120\noutput=0\n" },
            { "Bass Gate",     "threshold=-36\nrange=-60\nattack=1\nhold=80\nrelease=200\noutput=0\n" },
            { "Tom Punch",     "threshold=-28\nrange=-70\nattack=0.1\nhold=15\nrelease=60\noutput=0\n" },
            { "Snare Gate",    "threshold=-32\nrange=-65\nattack=0.5\nhold=30\nrelease=100\noutput=0\n" },
            { "Gated Pad",     "threshold=-40\nrange=-80\nattack=8\nhold=150\nrelease=600\noutput=0\n" },
            { "Breath Cut",    "threshold=-45\nrange=-40\nattack=3\nhold=40\nrelease=250\noutput=0\n" }
        };

        //--- Limiter --------------------------------------------------------------
        banks["limiter"] = {
            { "Master Safe",   "input=0\nceiling=-0.3\nrelease=80\ncharacter=0\n" },
            { "Loud Master",   "input=6\nceiling=-0.2\nrelease=50\ncharacter=0\n" },
            { "Warm Limit",    "input=4\nceiling=-0.5\nrelease=120\ncharacter=1\n" },
            { "Drum Peak",     "input=8\nceiling=-0.3\nrelease=30\ncharacter=0\n" },
            { "Gentle Ceiling", "input=2\nceiling=-1\nrelease=200\ncharacter=1\n" },
            { "Hard Stop",     "input=10\nceiling=-0.1\nrelease=10\ncharacter=0\n" },
            { "Track Safe",    "input=3\nceiling=-1\nrelease=100\ncharacter=0\n" },
            { "Stem Limit",    "input=2\nceiling=-0.5\nrelease=60\ncharacter=1\n" },
            { "Fast Peak",     "input=12\nceiling=-0.2\nrelease=8\ncharacter=0\n" },
            { "Soft Ceiling",  "input=5\nceiling=-1.5\nrelease=250\ncharacter=1\n" }
        };

        //--- Multiband ------------------------------------------------------------
        banks["multiband"] = {
            { "Master Glue",   "lowThreshold=-18\nlowRatio=2\nlowAttack=20\nlowRelease=200\nlowMakeup=1\n"
                               "midThreshold=-18\nmidRatio=2\nmidAttack=15\nmidRelease=180\nmidMakeup=1\n"
                               "highThreshold=-16\nhighRatio=2\nhighAttack=10\nhighRelease=150\nhighMakeup=0.5\n"
                               "mix=100\nbypass=0\n" },
            { "Drum Bus",      "lowThreshold=-24\nlowRatio=4\nlowAttack=8\nlowRelease=120\nlowMakeup=2\n"
                               "midThreshold=-20\nmidRatio=3\nmidAttack=5\nmidRelease=100\nmidMakeup=1.5\n"
                               "highThreshold=-18\nhighRatio=3\nhighAttack=3\nhighRelease=90\nhighMakeup=1\n"
                               "mix=100\nbypass=0\n" },
            { "Vocal Balance", "lowThreshold=-30\nlowRatio=3\nlowAttack=15\nlowRelease=180\nlowMakeup=0\n"
                               "midThreshold=-20\nmidRatio=2\nmidAttack=10\nmidRelease=160\nmidMakeup=1\n"
                               "highThreshold=-24\nhighRatio=2.5\nhighAttack=5\nhighRelease=120\nhighMakeup=0.5\n"
                               "mix=100\nbypass=0\n" },
            { "Bass Control",  "lowThreshold=-26\nlowRatio=6\nlowAttack=20\nlowRelease=200\nlowMakeup=3\n"
                               "midThreshold=-14\nmidRatio=1.5\nmidAttack=20\nmidRelease=200\nmidMakeup=0\n"
                               "highThreshold=-14\nhighRatio=1.5\nhighAttack=15\nhighRelease=180\nhighMakeup=0\n"
                               "mix=100\nbypass=0\n" },
            { "Gentle Level",  "lowThreshold=-20\nlowRatio=1.5\nlowAttack=25\nlowRelease=250\nlowMakeup=0.5\n"
                               "midThreshold=-20\nmidRatio=1.5\nmidAttack=25\nmidRelease=250\nmidMakeup=0.5\n"
                               "highThreshold=-20\nhighRatio=1.5\nhighAttack=25\nhighRelease=250\nhighMakeup=0.5\n"
                               "mix=100\nbypass=0\n" },
            { "Full Band",     "lowThreshold=-28\nlowRatio=5\nlowAttack=10\nlowRelease=150\nlowMakeup=2\n"
                               "midThreshold=-24\nmidRatio=4\nmidAttack=8\nmidRelease=140\nmidMakeup=2\n"
                               "highThreshold=-22\nhighRatio=4\nhighAttack=6\nhighRelease=130\nhighMakeup=1.5\n"
                               "mix=100\nbypass=0\n" },
            { "Stem Glue",     "lowThreshold=-20\nlowRatio=2\nlowAttack=20\nlowRelease=220\nlowMakeup=1\n"
                               "midThreshold=-20\nmidRatio=2\nmidAttack=20\nmidRelease=220\nmidMakeup=1\n"
                               "highThreshold=-20\nhighRatio=2\nhighAttack=20\nhighRelease=220\nhighMakeup=1\n"
                               "mix=100\nbypass=0\n" },
            { "Drum Parallel", "lowThreshold=-30\nlowRatio=8\nlowAttack=5\nlowRelease=90\nlowMakeup=5\n"
                               "midThreshold=-28\nmidRatio=6\nmidAttack=5\nmidRelease=90\nmidMakeup=4\n"
                               "highThreshold=-26\nhighRatio=5\nhighAttack=4\nhighRelease=90\nhighMakeup=3\n"
                               "mix=100\nbypass=0\n" },
            { "Podcast Level", "lowThreshold=-35\nlowRatio=3\nlowAttack=10\nlowRelease=180\nlowMakeup=2\n"
                               "midThreshold=-24\nmidRatio=3\nmidAttack=8\nmidRelease=160\nmidMakeup=2\n"
                               "highThreshold=-28\nhighRatio=2\nhighAttack=6\nhighRelease=140\nhighMakeup=1\n"
                               "mix=100\nbypass=0\n" },
            { "Cymbal Tame",   "lowThreshold=-12\nlowRatio=1.2\nlowAttack=20\nlowRelease=200\nlowMakeup=0\n"
                               "midThreshold=-14\nmidRatio=1.5\nmidAttack=10\nmidRelease=150\nmidMakeup=0\n"
                               "highThreshold=-24\nhighRatio=4\nhighAttack=3\nhighRelease=80\nhighMakeup=0\n"
                               "mix=100\nbypass=0\n" }
        };

        //--- Phaser ---------------------------------------------------------------
        banks["phaser"] = {
            { "Slow Shimmer",  "rate=0.12\ndepth=70\ncentre=600\nfeedback=40\nstages=1\nspread=70\nmix=45\noutput=0\n" },
            { "Studio Sweep",  "rate=0.25\ndepth=80\ncentre=800\nfeedback=50\nstages=2\nspread=60\nmix=50\noutput=0\n" },
            { "Subtle Motion", "rate=0.4\ndepth=35\ncentre=1200\nfeedback=20\nstages=0\nspread=40\nmix=30\noutput=0\n" },
            { "Deep Phase",    "rate=0.08\ndepth=95\ncentre=300\nfeedback=65\nstages=2\nspread=80\nmix=55\noutput=-1\n" },
            { "Vocal Phase",   "rate=0.6\ndepth=55\ncentre=1500\nfeedback=30\nstages=1\nspread=50\nmix=35\noutput=0\n" },
            { "Fast Wash",     "rate=2.5\ndepth=60\ncentre=900\nfeedback=45\nstages=1\nspread=90\nmix=50\noutput=0\n" },
            { "Guitar Phase",  "rate=0.7\ndepth=65\ncentre=500\nfeedback=55\nstages=1\nspread=60\nmix=50\noutput=-1\n" },
            { "Wide Phase",    "rate=0.18\ndepth=75\ncentre=1000\nfeedback=35\nstages=2\nspread=100\nmix=45\noutput=0\n" },
            { "Thin Phase",    "rate=0.3\ndepth=40\ncentre=2200\nfeedback=15\nstages=0\nspread=45\nmix=28\noutput=0\n" },
            { "Reverse Wash",  "rate=1.1\ndepth=85\ncentre=350\nfeedback=70\nstages=2\nspread=85\nmix=55\noutput=-2\n" }
        };

        //--- Pitch ----------------------------------------------------------------
        banks["pitch"] = {
            { "Octave Up",     "semitones=12\ncents=0\nwindow=50\ntone=20000\nmix=100\noutput=-2\n" },
            { "Octave Down",   "semitones=-12\ncents=0\nwindow=50\ntone=20000\nmix=100\noutput=-2\n" },
            { "Fifth Up",      "semitones=7\ncents=0\nwindow=40\ntone=12000\nmix=60\noutput=-1\n" },
            { "Detune Wide",   "semitones=0\ncents=12\nwindow=50\ntone=20000\nmix=50\noutput=0\n" },
            { "Fifth Down",    "semitones=-5\ncents=0\nwindow=30\ntone=9000\nmix=45\noutput=-1\n" },
            { "Formant Soft",   "semitones=0\ncents=-8\nwindow=80\ntone=6000\nmix=35\noutput=0\n" },
            { "Octave Harmony", "semitones=12\ncents=0\nwindow=45\ntone=10000\nmix=40\noutput=-1\n" },
            { "Fourth Up",      "semitones=5\ncents=0\nwindow=45\ntone=15000\nmix=55\noutput=-1\n" },
            { "Chorus Detune",  "semitones=0\ncents=25\nwindow=60\ntone=18000\nmix=45\noutput=0\n" },
            { "Deep Voice",     "semitones=-12\ncents=0\nwindow=90\ntone=5000\nmix=100\noutput=-3\n" }
        };

        //--- Reverb ("Verb") ------------------------------------------------------
        banks["reverb"] = {
            { "Small Room",     "size=30\ndecay=0.8\npredelay=8\ndamping=55\nlowcut=80\nwidth=90\nmix=20\n" },
            { "Plate",          "size=55\ndecay=2.2\npredelay=20\ndamping=35\nlowcut=120\nwidth=100\nmix=28\n" },
            { "Hall",           "size=80\ndecay=4\npredelay=35\ndamping=45\nlowcut=60\nwidth=100\nmix=30\n" },
            { "Large Space",    "size=95\ndecay=8\npredelay=60\ndamping=30\nlowcut=40\nwidth=100\nmix=35\n" },
            { "Tight Ambience", "size=15\ndecay=0.5\npredelay=0\ndamping=70\nlowcut=150\nwidth=80\nmix=15\n" },
            { "Dark Room",      "size=60\ndecay=3\npredelay=25\ndamping=80\nlowcut=100\nwidth=95\nmix=30\n" },
            { "Vocal Plate",    "size=50\ndecay=1.8\npredelay=25\ndamping=30\nlowcut=140\nwidth=100\nmix=22\n" },
            { "Drum Room",      "size=20\ndecay=0.6\npredelay=5\ndamping=60\nlowcut=120\nwidth=85\nmix=18\n" },
            { "Long Hall",      "size=85\ndecay=6\npredelay=40\ndamping=50\nlowcut=50\nwidth=100\nmix=32\n" },
            { "Shimmer Space",  "size=90\ndecay=10\npredelay=70\ndamping=25\nlowcut=60\nwidth=100\nmix=30\n" }
        };

        //--- Tape -----------------------------------------------------------------
        banks["tape"] = {
            { "Warm Tape",     "drive=6\ntone=-20\nwow=15\nflutter=10\nmix=100\noutput=-1\n" },
            { "Old Cassette",  "drive=10\ntone=-40\nwow=45\nflutter=35\nmix=100\noutput=-2\n" },
            { "Subtle Glue",   "drive=3\ntone=-5\nwow=5\nflutter=5\nmix=60\noutput=0\n" },
            { "Bright Tape",   "drive=8\ntone=25\nwow=10\nflutter=8\nmix=100\noutput=-1\n" },
            { "Worn Reel",     "drive=12\ntone=-30\nwow=70\nflutter=55\nmix=100\noutput=-3\n" },
            { "Dub Tape",      "drive=9\ntone=-25\nwow=30\nflutter=25\nmix=80\noutput=-2\n" },
            { "Master Tape",   "drive=4\ntone=-10\nwow=8\nflutter=6\nmix=100\noutput=-0.5\n" },
            { "Vocal Tape",    "drive=5\ntone=-15\nwow=6\nflutter=4\nmix=80\noutput=-1\n" },
            { "Drum Tape",     "drive=11\ntone=10\nwow=4\nflutter=4\nmix=70\noutput=-2\n" },
            { "Tape Flutter",  "drive=7\ntone=0\nwow=35\nflutter=70\nmix=90\noutput=-2\n" }
        };

        //--- Transient ------------------------------------------------------------
        banks["transient"] = {
            { "Punch",         "attack=60\nsustain=0\nsensitivity=-50\noutput=0\n" },
            { "Soft Attack",   "attack=-40\nsustain=10\nsensitivity=-55\noutput=0\n" },
            { "Drum Snap",     "attack=80\nsustain=-20\nsensitivity=-45\noutput=0\n" },
            { "Sustain Boost", "attack=0\nsustain=45\nsensitivity=-60\noutput=0\n" },
            { "Short Clap",    "attack=45\nsustain=-50\nsensitivity=-50\noutput=0\n" },
            { "Gentle Touch",  "attack=20\nsustain=15\nsensitivity=-65\noutput=0\n" },
            { "Kick Click",    "attack=90\nsustain=-10\nsensitivity=-40\noutput=0\n" },
            { "Snare Bite",    "attack=70\nsustain=-35\nsensitivity=-50\noutput=0\n" },
            { "Bass Tight",    "attack=30\nsustain=-40\nsensitivity=-55\noutput=0\n" },
            { "Room Reduce",   "attack=-20\nsustain=-70\nsensitivity=-45\noutput=0\n" }
        };

        //--- Width ----------------------------------------------------------------
        banks["width"] = {
            { "Mono",          "width=0\nmono=1\nswap=0\n" },
            { "Narrow 50",     "width=50\nmono=0\nswap=0\n" },
            { "Wide 130",      "width=130\nmono=0\nswap=0\n" },
            { "Extra Wide",    "width=170\nmono=0\nswap=0\n" },
            { "Safe Wide",     "width=115\nmono=0\nswap=0\n" },
            { "Swap Channels", "width=100\nmono=0\nswap=1\n" },
            { "Narrow 75",     "width=75\nmono=0\nswap=0\n" },
            { "Gentle Wide",   "width=110\nmono=0\nswap=0\n" },
            { "Mid Focus",     "width=140\nmono=0\nswap=0\n" },
            { "Wide 200",      "width=200\nmono=0\nswap=0\n" }
        };

        return banks;
    }
} // namespace

const std::vector<EffectPreset>& effectPresets (const std::string& typeId)
{
    static const std::map<std::string, std::vector<EffectPreset>> banks = buildBanks();
    static const std::vector<EffectPreset> none;

    const auto found = banks.find (typeId);
    return found == banks.end() ? none : found->second;
}

} // namespace phree::m3
