/*
 * MenuText.h
 *
 * Created: 04.11.2012 08:52:54
 *  Author: Julian
 *
 * Copyright (C) 2012-2026 Erica Synths
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * This file is part of the LXR firmware. It is licensed under the GNU General
 * Public License version 3, with the additional permission and terms in
 * NOTICE.md. See LICENSE and NOTICE.md in the root of the repository.
 */ 


#ifndef MENUTEXT_H_
#define MENUTEXT_H_

//-----------------------------------------------------------------
#define MENU_FILTER			1
#define MENU_WAVEFORM		2
#define MENU_AUDIO_OUT		3
#define MENU_ROLL_RATES		4
#define MENU_SYNC_RATES		5
#define MENU_LFO_WAVES		6
#define MENU_RETRIGGER		7
#define MENU_NEXT_PATTERN	8
#define MENU_SEQ_QUANT		9
#define MENU_TRANS			10
#define MENU_MIDI			11
#define MENU_MIDI_ROUTING	12
#define MENU_MIDI_FILTERING 13
#define MENU_PPQ_IN		 	14
#define MENU_MIX_FM		 	15
#define MENU_PPQ_OUT	 	16
#define MENU_FOLLOW		 	17
#define MENU_FX			 	18
#define MENU_DIST		 	19
#define MENU_RATIO		 	20
#define MENU_DELAY		 	21
#define MENU_REVERB		 	22
#define MENU_PAT_MODE	 	23
#define MENU_STEP_FLAM	 	24
#define MENU_STEP_SHIFT	 	25
#define MENU_AUDIO_OUT_FX	26
#define MENU_TRK_TEMPO		27
#define MENU_HUM_TIME		28
#define MENU_HUM_VOL		29
#define MENU_TRK_DELAY		30
#define MENU_STEP_PROB		31
#define MENU_SCENE_QUANT	32	// LICHOMAT v0.3
#define MENU_DUCK_SRC		33	// LICHOMAT v0.4 (plan D40)
#define MENU_DELAY_SYNC		34	// LICHOMAT v0.4 (plan D38)
#define MENU_TRIG_TIMING	35	// LICHOMAT v0.5
#define MENU_STEP_MICRO	36	// LICHOMAT v0.6
#define MENU_TRK_TPL		37
#define MENU_TPL_AMT		38
#define MENU_TRK_VTP		39	// LICHOMAT v0.7
#define MENU_TPL_SAVE		40
#define MENU_GEN_TYP		41	// LICHOMAT v0.8: the pattern generator (plan v0.8 G2)
#define MENU_GEN_STY		42
#define MENU_GEN_DEN		43
#define MENU_GEN_LEV		44
#define MENU_GEN_VAR		45
#define MENU_GEN_NOT		46
#define MENU_GEN_SED		47
#define MENU_GEN_UND		48
#define MENU_GEN_SRC		49
#define MENU_GEN_SHF		50
#define MENU_CLAVE		51	// LICHOMAT v0.11: the rhythm page
#define MENU_HITS		52

//-----------------------------------------------------------------
// Shared texts. Reduce mem usage by pooling common text
// all of these need to be 3 chars
const char menuText_ok[] 	= 	"ok ";
const char menuText_off[] 	= "off";
const char menuText_on[] 	= 	"on ";
const char menuText_mix[] 	= "mix";
const char menuText_fm[] 	= 	"fm ";
const char menuText_dash[] 	="---";
const char menuText_blank[] ="   ";
const char menuText_any[]  	= "any";
//-----------------------------------------------------------------
const char stepFlamNames[][4] =
{
	{6},		//number of entries
	{"off"},
	{"x2"},
	{"x3"},
	{"x4"},
	{"x6"},
	{"x8"}

	//{"+8"},

};
//-----------------------------------------------------------------
const char stepShiftNames[][4] =
{
	{15},		//number of entries
	{"-7"},
	{"-6"},
	{"-5"},
	{"-4"},
	{"-3"},
	{"-2"},
	{"-1"},
	{"0"},
	{"+1"},
	{"+2"},
	{"+3"},
	{"+4"},
	{"+5"},
	{"+6"},
	{"+7"},
	//{"+8"},

};
//-----------------------------------------------------------------
// LICHOMAT v0.2: the tempo of a track (PAR_TRACK_TEMPO), index 0..10
const char trackTempoNames[][4] =
{
	{11},		//number of entries
	{"1/4"}, {"1/3"}, {"1/2"}, {"2/3"}, {"3/4"}, {" x1"}, {"4/3"}, {"3/2"}, {" x2"}, {" x3"}, {" x4"},
};
//-----------------------------------------------------------------
// LICHOMAT v0.3: mute scenes at the bar or the step (PAR_SCENE_QUANT, plan D19)
const char sceneQuantNames[][4] =
{
	{2},		//number of entries
	{"bar"}, {"stp"},
};
//-----------------------------------------------------------------
// LICHOMAT v0.4: the voice that ducks the reverb (plan D40)
const char duckSrcNames[][4] =
{
	{7},		//number of entries
	{"off"}, {"dr1"}, {"dr2"}, {"dr3"}, {"snr"}, {"cym"}, {"hat"},
};
//-----------------------------------------------------------------
// LICHOMAT v0.4: synced delay times, by length (plan D38)
const char delaySyncNames[][4] =
{
	{10},		//number of entries
	{"off"}, {"16t"}, {"16"}, {"8t"}, {"16d"}, {"8"}, {"4t"}, {"8d"}, {"4"}, {"4d"},
};
//-----------------------------------------------------------------
// LICHOMAT v0.5: the trigger timing (PAR_TRIG_TIMING): at the sample, or at the block as v0.4
const char trigTimingNames[][4] =
{
	{2},		//number of entries
	{"smp"}, {"blk"},
};
//-----------------------------------------------------------------
// LICHOMAT v0.6: the groove templates (PAR_TRACK_TPL), and their long names for edit mode
const char trackTplNames[][4] =
{
	{12},		//number of entries
	{"off"}, {"swg"}, {"lay"}, {"lyb"}, {"rlx"}, {"2bt"}, {"psh"}, {"drg"},
	{"us1"}, {"us2"}, {"us3"}, {"us4"},	// LICHOMAT v0.7: us1..us4, the project's own templates
};
const char trackTplLongNames[][12] =
{
	{"off"}, {"even swing"}, {"lay back"}, {"lay bar"}, {"relax bar"}, {"two beat"}, {"push off"}, {"drag off"},
	{"user 1"}, {"user 2"}, {"user 3"}, {"user 4"},	// LICHOMAT v0.7
};
//-----------------------------------------------------------------
// LICHOMAT v0.7: the velocity templates (PAR_TRACK_VTP), their long names, and the own
// template's save slot (PAR_TRACK_TPL_SAVE)
const char trackVtpNames[][4] =
{
	{9},		//number of entries
	{"off"}, {"of8"}, {"ful"}, {"dep"}, {"qtr"}, {"us1"}, {"us2"}, {"us3"}, {"us4"},
};
const char trackVtpLongNames[][12] =
{
	{"off"}, {"offbeat 8th"}, {"full 16th"}, {"deep ghost"}, {"quarters"}, {"user 1"}, {"user 2"}, {"user 3"}, {"user 4"},
};
const char tplSaveNames[][4] =
{
	{5},		//number of entries
	{"---"}, {"us1"}, {"us2"}, {"us3"}, {"us4"},
};
//-----------------------------------------------------------------
// LICHOMAT v0.8: the generator's types (PAR_GEN_TYP), their long names, and und (PAR_GEN_UND)
const char genTypeNames[][4] =
{
	{6},		//number of entries
	{"---"}, {"hat"}, {"sub"}, {"prc"}, {"rar"}, {"prp"},
};
const char genTypeLongNames[][12] =
{
	{"off"}, {"hat ghosts"}, {"ghost kick"}, {"percussion"}, {"rare hits"}, {"propagate"},
};
// LICHOMAT v0.11: the claves (PAR_RHY_CLAVE), in the order of rhythm.h; --- is the track's own rhythm
const char claveNames[][4] =
{
	{21},		//number of entries
	{"---"}, {"4x4"}, {"ofb"}, {"bck"}, {"o16"}, {"gal"}, {"rlb"}, {"3o4"}, {"tre"}, {"cin"}, {"s32"},
	{"s23"}, {"r32"}, {"r23"}, {"bos"}, {"shi"}, {"suk"}, {"gah"}, {"sam"}, {"dem"}, {"hrd"},
};
const char claveLongNames[][12] =
{
	{"your own"}, {"four floor"}, {"offbeat"}, {"backbeat"}, {"off 16ths"}, {"gallop"}, {"rolling"},
	{"3 over 4"}, {"tresillo"}, {"cinquillo"}, {"son 3-2"}, {"son 2-3"}, {"rumba 3-2"}, {"rumba 2-3"},
	{"bossa"}, {"shiko"}, {"soukous"}, {"gahu"}, {"samba"}, {"dembow"}, {"hard groove"},
};
// LICHOMAT v0.14: what the bed's sounds are (PAR_BED_KIND), in the order of bed_kind_t
const char bedKindNames[BED_KINDS][4] =
{
	{"hum"}, {"wnd"}, {"cal"}, {"stl"}, {"stm"},
};
const char bedKindLongNames[BED_KINDS][8] =
{
	{"hum"}, {"wind"}, {"calls"}, {"steel"}, {"steam"},
};
const char genUndoNames[][4] =
{
	{2},		//number of entries
	{"---"}, {"und"},
};
//-----------------------------------------------------------------
// LICHOMAT v0.2: the trig conditions of PAR_STEP_PROB 101..115 (SeqStepTypes.h)
const char stepCondNames[][4] =
{
	{15},		//number of entries
	{"1:2"}, {"2:2"}, {"1:3"}, {"2:3"}, {"3:3"}, {"1:4"}, {"2:4"}, {"3:4"}, {"4:4"},
	{"Fil"}, {"!Fl"}, {"1st"}, {"!1s"}, {"Pre"}, {"!Pr"},
};
//-----------------------------------------------------------------
const char patModeNames[][4] =
{
	{2},		//number of entries
	{"off"},
	{"Aut"},

};
//-----------------------------------------------------------------
const char reverbNames[][4] =
{
	{1},		//number of entries
	{"Plt"},

};
//-----------------------------------------------------------------
const char delayNames[][4] =
{
	{3},		//number of entries
	{"Del"},
	{"Pp"},
	{"LR"},		// LICHOMAT v0.14: v0.6-v0.13's ping-pong

};
//-----------------------------------------------------------------
const char ratioNames[][4] =
{
	{6},		//number of entries
	{"1:1"},
	{"2:1"},
	{"3:1"},
	{"4:1"},
	{"6:1"},
	{"8:1"}
};
//-----------------------------------------------------------------
const char fxNames[][4] =
{
	{5},		//number of entries
	{"off"},
	{"drv"},
	{"rng"},
	{"cmp"},
	{"del"},
	//{"rev"}
};
//-----------------------------------------------------------------
const char distNames[][4] =
{
	{3},		//number of entries
	{"tub"},
	{"fld"},
	{"clp"}
};
//-----------------------------------------------------------------
const char ppqInNames[][4] =
{
	{2},		//number of entries
	{"4"},
	//{"8"},
	//{"16"},
	{"24"}

};
//-----------------------------------------------------------------
const char followNames[][4] =
{
	{4},		//number of entries
	{"off"},
	{"bar"},
	{"pat"},
	{"p+b"}
};
//-----------------------------------------------------------------
const char ppqOutNames[][4] =
{
	{6},		//number of entries
	{"2"},
	{"4"},
	{"8"},
	{"16"},
	{"24"},
	{"48"},
};
//-----------------------------------------------------------------
const char midiModes[][4]  =
{
	{2},		//number of entries
	{"trg"},
	{"nte"},
};
//-----------------------------------------------------------------
const char quantisationNames[][4]  =
{
	{5},		//number of entries
	{"off"},
	{"8"},
	{"16"},
	{"32"},
	{"64"},
};
//-----------------------------------------------------------------
const char transientNames[][4]  =
{
	{14},		//number of entries
	{"Snp"},
	{"Ofs"},
	{"Clk"},
	{"Ck2"},
	{"Tik"},
	{"Kik"},
	{"Rim"},
	{"Drp"},
	{"Hat"},
	{"Clp"},
	{"Kk2"},
	{"Snr"},
	{"Tom"},
	{"Sp2"},
	
};


//-----------------------------------------------------------------
const char nextPatternNames[][4]  =
{
	{15},		//number of entries
	{"p1"},
	{"p2"},
	{"p3"},
	{"p4"},
	{"p5"},
	{"p6"},
	{"p7"},
	{"p8"},
	{"r2"},
	{"r3"},
	{"r4"},
	{"r5"},
	{"r6"},
	{"r7"},
	{"r8"},
};
//-----------------------------------------------------------------
const char retriggerNames[][4]  =
{
	{7},		//number of entries
	{"off"},
	{"v1"},
	{"v2"},
	{"v3"},
	{"v4"},
	{"v5"},
	{"v6"},
};
//-----------------------------------------------------------------
const char lfoWaveNames[][4]  =
{
	{8},		//number of entries
	{"sin"},
	{"tri"},
	{"sup"},
	{"sdn"},
	{"sqr"},
	{"rnd"},
	{"xup"},
	{"xdn"},
};
//-----------------------------------------------------------------
const char rollRateNames[][4]  =
{
	{11},		//number of entries
	{"One"},
	{"1/1"},
	{"1/2"},
	{"1/3"},
	{"1/4"},
	{"1/6"},
	{"1/8"},
	{"12"},
	{"16"},
	{"24"},
	{"32"},
};
//-----------------------------------------------------------------
const char syncRateNames[][4]  =
{
	{14},		//number of entries
	{"off"},
	{"4/1"},
	{"2/1"},
	{"1/1"},
	{"1/2"},
	{"1/3"},
	{"1/4"},
	{"1/6"},
	{"1/8"},
	{"12"},
	{"16"},
	{"32"},
	{"8B"},		// LICHOMAT v0.14: 8 and 16 bars, last: a kit stores the place in this list
	{"16B"},
};
//-----------------------------------------------------------------
const char waveformNames[][4]  =
{
	{6},		//number of entries
	{"Sin"}	,
	{"Tri"}	,
	{"Saw"}	,
	{"Rec"}	,
	{"Noi"}	,
	{"PWM"}	,

};
//-----------------------------------------------------------------
const char outputNames[][7]  =
{
	{7},		//number of entries
	{"St1"}	,	//Stereo Out DAC 1
	{"St2"}	,	//Stereo Out DAC 2
	{"L1"}	,	//Mono Out Left DAC 1
	{"R1"}	,	//Mono Out Right DAC 1
	{"L2"}	,	//Mono Out Left DAC 2
	{"R2"}	,	//Mono Out Right DAC 2
	{"FX"}	,	//to FX Bus
};
//-----------------------------------------------------------------
//output routing for FX processor, without FX target
const char outputNamesFx[][7]  =
{
	{6},		//number of entries
	{"St1"}	,	//Stereo Out DAC 1
	{"St2"}	,	//Stereo Out DAC 2
	{"L1"}	,	//Mono Out Left DAC 1
	{"R1"}	,	//Mono Out Right DAC 1
	{"L2"}	,	//Mono Out Left DAC 2
	{"R2"}	,	//Mono Out Right DAC 2

};
//-----------------------------------------------------------------
const char filterTypes[][8]  =
{
	{8},		//number of entries
	{"LP"}	,	//1 - 001
	{"HP"}	,	//2 - 010
	{"BP"}	,	//3 - 011
	{"UBP"}	,	//4 - 100
	{"Nch"}	,	//5 - 101
	{"Pek"}	,	//6 - 110
	{"LP2"}	,	//1 - 001
	{"off"}	,	//7 - 111
	//{"All"}	,	//7 - 111
};

//-----------------------------------------------------------------
const char midiRoutingNames[][6] =
{
		{6},	// number of entries
		{"off"},
		{"U2M"},
		{"M2M"},
		{"A2M"},
		{"M2U"},
		{"M2A"},
};
//-----------------------------------------------------------------
const char mixFmNames[][6] =
{
		{2},	// number of entries
		{"FM"},
		{"Mix"},

};
//-----------------------------------------------------------------
const char midiFilterNames[][16] =
{
	{16},	// number of entries
	{"off"},
	{"N"},
	{"R"},
	{"RN"},
	{"C"},
	{"CN"},
	{"CR"},
	{"CRN"},
	{"P"},
	{"PN"},
	{"PR"},
	{"PRN"},
	{"PC"},
	{"PCN"},
	{"PCR"},
	{"all"},
};
//-----------------------------------------------------------------
// these must correspond with shortNamesEnum
const char shortNames[][4]  =
{
	{""},
	{"coa"},
	{"fin"},
	{"atk"},
	{"dec"},
	{"eg2"},
	{"mod"},
	{"amt"},
	{"frq"},
	{"drv"},
	{"vol"},
	{"pan"},
	{"noi"},
	{"rpt"},
	{"mix"},	
	{"res"},
	{"typ"},
	{"f1"},
	{"f2"},
	{"g1"},
	{"g2"},
	{"wav"},
	{"dst"},
	{"snc"},
	{"rtg"},
	{"ofs"},
	{"voi"},
	{"slp"},
	{"d1"},		
	{"d2"},
	{"eqg"},
	{"eqf"},
#if USE_CODEC_EQ
	{"eq "},
	{"lim"},
	{"rel"},
	{"max"},
	{"min"},
#endif
	{"rrt"},	// LICHOMAT v0.11: rol is the scatter part
	{"mrp"},
	{"nte"},
	{"prb"},
	{"stp"},
	{"len"},
	{"rot"},
	{"bpm"},
	{"ch"},
	{"out"},
	{"srt"},
	{"nxt"},
	{"mod"},
	{"vel"},
	{"fch"},
	{"flw"},
	{"qnt"},
	{"trk"},
	{"val"},
	{"shu"},
	{"ssv"},
	{"x"},
	{"y"},
	{"flx"},
	{"mid"},
	{"mrt"}, // midi routing
	{"mtx"}, // midi tx
	{"mrx"},  // midi rx
	{"cki"},  // trigger clock in ppq
	{"cko"},  // trigger clock out1 ppq
	{"co2"},  // trigger clock out2 ppq
	{"pcr"}, // pattern change resets bar counter
	{"pwm"},
	{"col"},
	{"d/w"},
	{"rat"},
	{"tre"},
	{"ton"},
	{"gai"},
	{"fbk"},
	{"rng"},
	{"tim"},
	{"pre"},
	{"ref"},
	{"p1"},
	{"p2"},
	{"p3"},
	{"p4"},
	{"kcm"},
	{"flm"},
	{"shf"},
	{"tmp"}, {"hmt"}, {"hmv"}, {"dly"},	// LICHOMAT v0.2
	{"slt"}, {"sld"}, {"scn"},	// LICHOMAT v0.3
	{"lvl"}, {"siz"}, {"mod"}, {"frz"}, {"syn"}, {"dck"}, {"ddp"}, {"djf"}, {"djr"},	// LICHOMAT v0.4
	{"trg"},	// LICHOMAT v0.5
	{"mic"}, {"tpl"}, {"amt"}, {"rqn"},	// LICHOMAT v0.6
	{"vtp"}, {"vdp"}, {"sav"},	// LICHOMAT v0.7
	{"typ"}, {"sty"}, {"den"}, {"lev"}, {"var"}, {"not"}, {"sed"}, {"und"}, {"src"}, {"shf"},	// LICHOMAT v0.8
	{"dub"}, {"voi"}, {"drt"},	// LICHOMAT v0.9
	{"col"}, {"mov"}, {"snd"}, {"knd"},	// LICHOMAT v0.14
	{"VOI"}, {"COL"}, {"SND"}, {"DUB"}, {"DJF"},	// capitals: the PLAY knob, not something of the voice
	{"clv"}, {"dst"}, {"swg"},	// LICHOMAT v0.11

};
//-----------------------------------------------------------------
// These correspond with the catNamesEnum in menu.h
const char catNames[][16] =
{
	{""},
	//01234567
	{"Oscilltr"},
	{"Veloc EG"},
	{"Mod EG"},
	{"PitchMod"},
	{"FM"},
	{"Voice"},
	{"Noise"},
	{"Nois/Osc"},
	{"Filter"},
	{"Mod Osc"},
	{"LFO"},
	{"Transnt"},
	{"EQ"},
#if USE_CODEC_EQ		
	{"Limiter"},
#endif
	{"Pattern"},
	{"Sound"},
	{"Step"},
	{"Euklid"},		
	{"Global"},	
	{"Velocity"},
	{"Parametr"},
	{"Sequencr"},
	{"Generatr"},
	{"MIDI"},
	{"Clock"},
	{"Fx"},
};
//-----------------------------------------------------------------
// these must correspond to longNamesEnum
// LICHOMAT v0.6: at most 8 characters, the columns that edit mode leaves after the category (E4.10)
const char longNames[][16] =
{
	{""},
	//01234567
	{"Coarse"},
	{"Fine"},
	{"Attack"},
	{"Decay"},
	{"Amount"},
	{"Frequncy"},
	{"Overdriv"},
	{"Volume"},
	{"Panning"},
	{"Mix"},
	{"RepeatCt"},
	{"Resnance"},
	{"Type"},
	{"Gain"},
	{"Waveform"},
	{"DstParam"},
	{"ClockSnc"},
	{"Retriggr"},
	{"Offset"},		
	{"DstVoice"},
	{"Slope"},
	{"Dcy Clsd"},
	{"Dcy Open"},
#if USE_CODEC_EQ		
	{"Enable"},
	{"Release"},
	{"Threshold max"},
	{"Threshold min"},
#endif		
	{"RollRate"},
	{"Morph"},
	{"Note"},
	{"Prbablty"},
	{"Number"},
	{"Length"},
	{"Steps"},
	{"Rotation"},
	{"Tempo"},
	{"AudioOut"},
	{"Channel"},
	{"SampleRt"},
	{"NextPatt"},
	{"Phase"},
	{"Mode"},
	{"Vol mod"},
	{"Fetch"},	
	{"Follow"},	
	{"Quantize"},
	{"AutTrack"},
	{"Aut Dest"},
	{"AutValue"},
	{"Shuffle"},
	{"Screensv"},
	{"X Positn"},
	{"Y Positn"},
	{"Flux"},
	{"Velocity"},
	{"Freqcy 1"},
	{"Freqcy 2"},
	{"Gain 1"},
	{"Gain 2"},
	{"Routing"}, // midi routing
	{"Transmit"}, // midi tx filtering
	{"Receive"}, // midi rx filtering
	{"In PPQ"},
	{"Out1 PPQ"},
	{"Out2 PPQ"},
	{"GateMode"},
	{"PCReset" }, // reset bar counter on manual pattern change
	{"PulsWdth"},
	{"Color"},
	{"Dry/Wet"},
	{"Ratio"},
	{"Threshld"},
	{"Tone"},
	{"Feedback"},
	{"Range"},
	{"Time"},
	{"PreDelay"},
	{"Reflxion"},
	{"Param 1"},
	{"Param 2"},
	{"Param 3"},
	{"Param 4"},
	{"KitChMde"},
	{"Flam"},
	{"Shift"},
	{"TrkTempo"}, {"HumTime"}, {"HumVol"}, {"TrkDelay"},	// LICHOMAT v0.2
	{"Slide tm"}, {"Slide"}, {"SceneChg"},	// LICHOMAT v0.3
	{"rev lvl"}, {"rev size"}, {"rev mod"}, {"rev frz"}, {"dly sync"},	// LICHOMAT v0.4
	{"duck src"}, {"duck dpt"}, {"DJ filtr"}, {"DJ reso"},
	{"Trig tmg"},	// LICHOMAT v0.5
	{"Micro"}, {"Template"}, {"Tpl amt"}, {"RecQuant"},	// LICHOMAT v0.6
	{"Vel tpl"}, {"Vel dpth"}, {"Save tpl"},	// LICHOMAT v0.7
	{"Gen type"}, {"Style"}, {"Density"}, {"Ghost dB"}, {"Variant"}, {"Note ofs"}, {"Seed"}, {"Undo"}, {"Source"}, {"Copy shf"},	// LICHOMAT v0.8
	{"Dub echo"}, {"Void"}, {"Dirt"},	// LICHOMAT v0.9
	{"Colour"}, {"Movement"}, {"Sounds"}, {"Kind"},	// LICHOMAT v0.14
	{"Clave"}, {"Hits"}, {"Swing"},	// LICHOMAT v0.11
};


#endif /* MENUTEXT_H_ */
