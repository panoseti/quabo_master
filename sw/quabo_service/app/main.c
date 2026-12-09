//UDP-based service routine for the PANOSETI Quadrant Board
////////////////////////////Gold Firmware///////////////////////////////////////////////

//#define GOLD_COPY
//To permit printing some debug messages
//#define VERBOSE
//To save a few kB of code space, get rid of the InitRemap()
#define USE_SIMPLE_INIT
//Also ned to select whether it's the QFP or BGA version.  Comment this out for QFP
//#define REMAP_FOR_BGA

//In hw13, added a pin to select one of two IP addresses on J3, abandoned UART
//#define READ_IP_ADDR_FROM_J3

//prevent setting the PH readout to a longer value than we've allocated storage for
#define MAX_STOP_CHANNEL 69

//Define this to make it impossible to set this remotely
#define ADCCLKPHASE 5

//We have 24b counter values but only 16b allocated for them.  So set this from 0 to 8 to scale the raw value by a power of two
#define IM_TRUNC_FACTOR 0
//Define this when using the hardware v08 or above; takes into account interface change for
//  the extra adc_clk_phase bit
#define HW_GTV08
//DEfine this when remapping  the PH data
#define PH_REMAP

//define this when high speed mode is enable
//#define HIGH_SPEED_MODE
#define SUB_BL
#include <stdio.h>

#include "xparameters.h"
#include "xgpio.h"
#include "netif/xadapter.h"

#include "platform.h"
#include "platform_config.h"
#if defined (__arm__) || defined(__aarch64__)
#include "xil_printf.h"
#endif

#include "lwip/udp.h"
#include "lwipopts.h"
#include "xil_cache.h"
#include "xspi.h"
#include "xspi_l.h"
#include "xllfifo.h"
#include "xsysmon.h"
#include "xwdttb.h"
//#include "ip_addr.h"
#include "xintc.h"
//This is set to 0 in lwipopts.h, but system doesn't see it
#define LWIP_DHCP 0
#if LWIP_DHCP==1
#include "lwip/dhcp.h"
#endif

#include "gpio_spi_sel.h"
#include "flash.h"
#include "EthCore_Configuration.h"
#include "packet_header.h"
#include "hs_ph.h"
#include "netif/etharp.h"
/////////////////////////// HARDWARE INSTANCES  ////////////////////////////////////////
//The SPI interface
XSpi Spi; /* The instance of the SPI device */
XSpi_Config *ConfigPtr;	/* Pointer to Configuration data */
#define TMP125_SPI_MASK 0x01	//Temp sensor
#define DAQADC_SPI_MASK 0x02	//The LTC2170
#define HKADC_SPI_MASK 0x04		//The LTC2496
#define HV_DAC_SPI_MASK 0x08	//The AD5686
#define VCO1_DAC_SPI_MASK 0x10	//For WR TCVCXO
#define VCO2_DAC_SPI_MASK 0x20  //For WR VCXO

//The PulseHeight mode FIFO
//XLlFifo PH_Fifo;
//The Image mode FIFO
//XLlFifo IM_Fifo;
//A pointer to one or the other
//XLlFifo Current_Fifo;
#define XPAR_AXI_ETHERNET_0_BASEADDR 0x40C00000U
#define XPAR_AXI_ETHERNET_1_BASEADDR 0x40C40000U
//There is dual-channel GPIO; chan 1 is output, 2 is input
XGpio Gpio;
#define GPIO_ADD XPAR_GPIO_BASEADDR
#define GPIO_OUT_CHAN 1
#define GPIO_IN_CHAN 2

XGpio Gpio_mech;

//The XADC Stuff
#define SYSMON_DEVICE_ID 	XPAR_SYSMON_0_DEVICE_ID
static XSysMon SysMonInst;

//The science payload size
#define SCI_BUF_SIZE 528

//Command packets will be sent to this port,
// and command echo responses will be sent from this port
#define UDP_CMD_PORT 60000
//Science packets will be sent to this port
#define UDP_SCI_PORT 60001
//Send housekeeping to this port
#define UDP_HK_PORT 60002

//The MAROC_Slow_Control hardware module can be accessed through this address
#define MAROC_SC XPAR_MAROC_SLOW_CONTROL_0_S00_AXI_BASEADDR
/*
 * The interface to the slow control module
wire [31:0] par_data_in = slv_reg0;
wire SC_reset = slv_reg2[0];
wire maroc_reset = slv_reg2[1];
wire wr_par_data = slv_reg2[2];
wire rd_par_data = slv_reg2[3];
wire [3:0] chan_enable = slv_reg2[7:4];
wire SC_go = slv_reg2[8];
and slv_reg1 is the par_data_out (readback from the MAROCs)
*/
//WR SPI INTERRUPT
#define WR_INTERRUPT_INTR 5
//The MAROC_data_capture hardware module can be accessed through this address
#define MAROC_DC XPAR_MAROC_DC_0_S00_AXI_BASEADDR
#define ACQ_MODE_PH 		0x01
#define ACQ_MODE_IM 		0x02
#define ACQ_MODE_HS_IM		0x03
#define ACQ_MODE_IM_8BIT	0x06
#define ACQ_MODE_HS_IM_8BIT	0x07

#define AXI_HS_IM_RAM_ADDR	0x44A80000
#define AXI_HS_PH_RAM_ADDR	0x44A50000

#define PH_PACKET_VER		1
#define IM_PACKET_VER		0
#define ADC_LATENCY_SKIP_VAL 10
 /* The interface to the maroc_dc module
wire [2:0] adc_clk_phase_sel =  slave_reg8[13:11];
wire [1:0] mode_enable = slave_reg8[10:9]; //00 for none, 01 for PH, 10 for IM, 11 for both
wire [264:0] trigger_mask = {slave_reg8[8:0],
                            slave_reg7,
                            slave_reg6,
                            slave_reg5,
                            slave_reg4,
                            slave_reg3,
                            slave_reg2,
                            slave_reg1,
                            slave_reg0};
wire [7:0] frame_interval = slave_reg9[7:0];
wire [7:0] hold1_delay = slave_reg9[15:8];
wire [7:0] hold2_delay = slave_reg9[23:16];
wire [7:0] ph_stop_chan = slave_reg9[30:24];
wire counter_reset = slave_reg9[31];
*/

void XSpi_Abort(XSpi *InstancePtr);

/* defined by each RAW mode application */
void tcp_fasttmr(void);
void tcp_slowtmr(void);

/* missing declaration in lwIP */
void lwip_init();

#if LWIP_DHCP==1
extern volatile int dhcp_timoutcntr;
err_t dhcp_start(struct netif *netif);
#endif

extern volatile int TcpFastTmrFlag;
extern volatile int TcpSlowTmrFlag;
extern volatile int interrupt_counter;

static struct netif server_netif;
struct netif *echo_netif;
int recvd_pkt_number = 0;
struct pbuf * recvd_pkt;
static 	struct pbuf *hk_pbuf;

//Function Prototypes
void print_ip(char *msg, struct ip4_addr *ip);
void print_ip_settings(struct ip4_addr *ip, struct ip4_addr *mask, struct ip4_addr *gw);
//Called when a packet received by GbEMAC
void recv_callback(void *arg, struct udp_pcb *tpcb, struct pbuf *p, struct ip4_addr *addr, u16_t port);

//Write the 829-bit serial setup data to the MAROC chip(s).  Read back the data and fill the out_ptr array
//Bits 3:0 of chip_mask indicate which chip(s) to write- a 1 in each position writes that chip
//All chips are written in parallel, so must supply data for all four even if some are masked
// (that data will be unused for the masked chips)
//Data read back will be put in a u32 array and needs to be de-interleaved at a higher level
void Set_MAROC_registers(u8 chip_mask, u32* chip0,u32* chip1,u32* chip2,u32* chip3, u32* out_ptr);

//Set the high voltage- takes a pointer to four 16-bit values
void Set_HV(u16* data_ptr);

//Update the GPIO that controls the stim, hv_enable, etc
void UpdateGPIO(void);
//Update the output channel of axi_gpio_mech (shutter, shutter override, focus, fan, pps_cleaner hold)
void UpdateGPIO_mech(u32 transient);

//Set one of the DACs that control the White Rabbit VCOsnetif
void Set_WRDAC(u8 which_dac, u16 value);

//Set the parameters associated with data acquisition modes.
//parameters, all u16:
/*	acq_mode
 * 	acq_int
 * 	hold1 delay
 * 	hold2 delay
 * 	adc clock phase
 * 	monitor channel
 */
void Set_Acquisition(u16* dataptr);

//Reset the system
void ResetSys(u16 reset_mask);

//Set channel Mask- a 1 in any bit position masks that channel
void SetChannelMask(u8* data_ptr);
//Set GOE Masks- a 1 in any bit position masks that channel
// only two channels are valid.
void SetGOEMask(u8* data_ptr);
//Read the HK ADC, and values from temp sensor, etc.  Put results in u16 array.  If SPI is busy, return -1
int GetHouseKeeping(void);
void GetTMP125(void);

void SetupLTC2170(void);

//Send the housekeeping data
void SendHouseKeeping(void);

//Initialize the ph_baseline array
int PH_BL_Init(u16 * ph_baseline_array);
//Get ph data triggered by SW
int Read_SW_PH();
//Write baseline to FPGA memory
int Write_BL(u16 * ph_baseline_array);

void InitXADC(void);

//Wait some number of interrupt ticks, about 160ms/tick
void waitabit(u8 val);

#ifdef PH_REMAP
void InitRemap(u16* array);
#endif

//This gets called when the WR interrupt is asserted, to indicate that MB can use the SPI bus
void WR_int_callback();

//Get the firmware ID value, programmed at configuration
void get_FWID(void);

//Get the shutter status, including shutter_status and light_sensor_status
void Get_shutter_status(void);

//send software pps
void Software_PPS(void);

int set_focus(u16 target, int* statptr);
int move_stepper(int steps, u8 last_phase, u8 limit_override);
int get_stored_focus(void);
void store_focus(int position);
u8 focus_limit_dark(void);
void ChangeStepper(u8 phase);
//Send the results of the focus motor operation
void SendStepperData(int * statptr);
//Get the firmware ID value, programmed at configuration

//Get mac address for the specified IP address
int GetMacAddress(struct netif *netif, ip4_addr_t *dst_ip_ptr, struct eth_addr **dst_mac_ptr);
int UdpSendData(ip4_addr_t *dst_ip_ptr, u16 port, char *d);
//print the information of the packets
void print_packet_info(EthPacketHeader_Keys ethpacketheader_key);
//The udp pcb for sending and receiving command and housekeeping
struct udp_pcb *cmd_pcb;
//The udp pcb for sending science
struct udp_pcb *sci_pcb;
//The udp pcb for sending housekeeping
struct udp_pcb *hk_pcb;

//Increment this each time a science packet is sent
u16 packet_number = 0;

//Increment in timer interrupt
u32 elapsed_time = 0;
u8 hk_timer = 0;

//keep track of these when the acquisition parameters are set
u8 acq_mode = 0;
u16 stop_channel = 65;
u8 stim_level = 0;
u8 stim_rate = 0;
u8 stim_on = 0;
u8 hv_rstb = 0;
u8 led_flasher_sel = 1;
u8 pps_sw = 0;
u8 ext_pps_io=1;
// spi_sel = 0 is for WR control, = 1 for MB control
u8 spi_sel = 0;
// Set to 1 to arm the WR interrupt logic
u8 wr_int_arm = 0;
u8 SPI_flag;
u8 ET_clk_reset = 0;

//u8 shutter_power = 0;
//u8 shutter_open = 0;
u8 shutter_command = 1;
//axi_gpio_mech bit22: shutter override, on the shutter board's sd2_so pin (D21, quabo at pos1 only).
//Command 0x12. Default low (also the GPIO reset value).
u8 shutter_override = 0;
u8 focus_limits_on = 0;
u8 fan_speed = 0;
//axi_gpio_mech bit30: 1 holds pps_cleaner in reset (pps_out = 0); after a release the next
//PPS rising edge on SMA_J1 aligns it again. Command 0x11.
u8 pps_cleaner_hold = 0;

u8 flash_rate = 0;
u8 flash_level = 0;
u8 flash_width = 0;


//Send this out in the first housekeeping packet then set to 0, to flag any reboots
char first_hk_pkt = 0xaa;
//We'll read the board location on powerup and over-write this value
u16 board_location = 0x1234;

//We'll read the HK ADC every timer interrupt, if the SPI isn't busy.  This is because
//  the ADC is so slow (~150ms/conversion).  We'll put the values here, and keep a pointer
// to the next channel to be converted
u8 hkadc_channel = 0;
u16 hkadc_array [16] = {0};
u16 tmp125_val = 0;
//If this is zero, only send an HK packet in response to the HK command.
// Else, send one every approx hk_interval seconds
u8 hk_interval = 1;

//we will get shutter_status and light_sensor_status from gpio_mech[5] and gpio_mech[6]
u8 shutter_light_sensor_status = 0;
//We'll subtract off a fixed baseline from the PH data.  Reserve 64 * 4 u16 values
// (it'd probably be OK to just use a single value for each ADC channel- 4 values total.  If RAM becomes a problem, and we need that 512B back, could reconsider)
u16 ph_baseline_array[256];

//Save the HV values so we can restore them after a BL_Init
u16 HV_settings [4] = {0,0,0,0};

u8 SPI_chan_mask;
u8 SPI_TxBuf[3];
u8 SPI_RxBuf[3];
u8 SPI_flag;
u8 SPI_bytes_to_send = 0;

u8 Is_quabo0 = 0;
#if defined (__arm__) && !defined (ARMR5)
#if XPAR_GIGE_PCS_PMA_SGMII_CORE_PRESENT == 1 || XPAR_GIGE_PCS_PMA_1000BASEX_CORE_PRESENT == 1
int ProgramSi5324(void);
int ProgramSfpPhy(void);
#endif
#endif
//We'll read the 64-bit firmware ID into these two
u32 FWID_0;
u32 FWID_1;

//We'll store the PCB revision here
u8 PCBrev = 0;

//We may hard-code these  later
u16 ENDZONESIZE = 300;
u16 BACKOFF = 200;
u16 STEPONTIME = 10000;
u16 STEPOFFTIME = 10000;

#define FLASH_MBREGION_BASE 0xf10000

u16 DeviceId;
int Status;

//Here are the key parameters in our system
EthPacketHeader_Keys ethpacketheader_key={
		{0x54, 0xee, 0x75, 0x56, 0xb3, 0xc5},	//dst mac
		{0x00, 0x0a, 0x35, 0x00, 0x01, 0x03},	//src mac
		{192, 168, 3, 251},						//src ip
		{192, 168, 1, 100},						//dst ip
		49153,									//src port
		60001,									//dst port
		{0xfb, 0x03, 0x00, 0x00},				//board_loc
		0x03,									//acqmode
		556,									//total_len
		536,									//length
};

EthPacketHeader_Keys ethpacketheader_hsph={
		{0x54, 0xee, 0x75, 0x56, 0xb3, 0xc5},	//dst mac
		{0x00, 0x0a, 0x35, 0x00, 0x01, 0x03},	//src mac
		{192, 168, 3, 251},						//src ip
		{192, 168, 1, 100},						//dst ip
		49153,									//src port
		60001,									//dst port
		{0xfb, 0x03, 0x00, 0x00},				//board_loc
		0x01,									//acqmode
		556,									//total_len
		536,									//length
};
u8 remap_w[256],remap_r[256];
u16 bl_w[256], bl_r[256];
//u8 wegetdata = 0;
struct ip4_addr host_ipaddr;
u16_t host_cmdport = UDP_CMD_PORT;

/**************************************************/
// the next is used for configuring the ip and mac addresses for ph and im packets
struct eth_addr ph_mac;
struct eth_addr *ph_mac_ptr = &ph_mac;
struct ip4_addr ph_ipaddr;
ip4_addr_t *ph_ip_ptr = &ph_ipaddr;

struct eth_addr im_mac;
struct eth_addr *im_mac_ptr = &im_mac;
struct ip4_addr im_ipaddr;
ip4_addr_t *im_ip_ptr = &im_ipaddr;
/**************************************************/
int main()
{
#ifdef GOLD_COPY
	xil_printf("*************Quabo GOLD Firmware*************\n\r");
#else
	xil_printf("*************Quabo Firmware*************\n\r");
#endif
	/******************************************************************/
 	volatile int delay;
 	//initialize baseline array to zero.  We'll fill it when commanded, after setting up the MAROCs
 	for (delay = 0; delay < 256; delay++)ph_baseline_array[delay] = 0;

	  // Initialize the SPI driver so that it is  ready to use.
	 ConfigPtr = XSpi_LookupConfig(XPAR_SPI_0_DEVICE_ID);
	 	 if (ConfigPtr == NULL) return XST_DEVICE_NOT_FOUND;
	 Status = XSpi_CfgInitialize(&Spi, ConfigPtr,ConfigPtr->BaseAddress);
	 	 if (Status != XST_SUCCESS) return XST_FAILURE;
	 	XSpi_Reset(&Spi);
	 	 // Start the SPI driver so that the device is enabled.
	 	XSpi_Start(&Spi);
	 	 //Disable Global interrupt to use polled mode operation
	 	XSpi_IntrGlobalDisable(&Spi);

	 	//Set up the LTC2170 in 1-lane, 12-bit mode
	 	//SetupLTC2170();

	 	//Set up the XADC
	 	InitXADC();
	 	//Set up the GPIO
		 Status = XGpio_Initialize(&Gpio, XPAR_GPIO_DEVICE_ID);
		 if (Status != XST_SUCCESS)  return XST_FAILURE;
		 /* Set the direction for all signals of first channel to be outputs, other to be inputs */
		 XGpio_SetDataDirection(&Gpio, GPIO_OUT_CHAN, 0x0);
		 XGpio_SetDataDirection(&Gpio, GPIO_IN_CHAN, 0xffffffff);
		 //Set HVRSTb low, so HV disabled, stim off, stim_level= 0

		 //Set up the GPIO for the mechanical stuff
		 Status = XGpio_Initialize(&Gpio_mech, XPAR_AXI_GPIO_MECH_DEVICE_ID);
		 if (Status != XST_SUCCESS)  return XST_FAILURE;
		 /* Set the direction for all signals of first channel to be outputs, other to be inputs */
		 XGpio_SetDataDirection(&Gpio_mech, GPIO_OUT_CHAN, 0x0);
		 XGpio_SetDataDirection(&Gpio_mech, GPIO_IN_CHAN, 0xffffffff);
		 //Shutter command high, all other outputs low
		 UpdateGPIO_mech(0);

		 //Keep bit31 = ext_pps_io (1: SMA_J1 is an input, as the GPIO reset value C_DOUT_DEFAULT);
		 //writing 0 here would turn J1 into an output until UpdateGPIO() below
		 XGpio_DiscreteWrite(&Gpio, GPIO_OUT_CHAN, (u32)ext_pps_io << 31);
		 //Set HVRSTb low, so HV disabled, stim on, stim_level= 50%
		 stim_on = 1;
		 stim_level = 0x80;
		 //default is wr control
		 spi_sel = 0;
		 //disable wr interrupt
		 wr_int_arm = 0;
		 UpdateGPIO();
		 //Set the HVs to 0.  Need to do this to make the VREF input of the AD5686 behave properly
		 //Set_HV(HV_settings);
		 /***********we implemented ph mode in FPGA*************/
		 //The PulseHeight mode FIFO
		 //XLlFifo_Config *Config;
		 /* Initialize the Device Configuration Interface driver */
		 /*
		 Config = XLlFfio_LookupConfig(XPAR_AXI_FIFO_MM_S_PH_DEVICE_ID);
		 if (!Config) {
			xil_printf("No config found for %d\r\n", XPAR_AXI_FIFO_MM_S_PH_DEVICE_ID);
			return XST_FAILURE;
		 }
		Status = XLlFifo_CfgInitialize(&PH_Fifo, Config, Config->BaseAddress);
		if (Status != XST_SUCCESS) {
			xil_printf("Initialization failed\n\r");
			return Status;
		}
		*/
#ifdef PH_REMAP
		//Need to define a map array.
#ifdef USE_SIMPLE_INIT
#ifdef REMAP_FOR_BGA
		//Not sure why this is a u16 array, rather than u8
		//u16 remap_array [256] = {
		u8 remap_array [256] = {
                24,     23,     240,    136,        8,      7,      241,        137,        9,      21,     225,        168,        25,     5,      224,    169,
                26,     4,      208,    185,        10,     20,     209,        184,        11,     19,     193,        200,        27,     3,      192,    201,
                28,     18,     176,    216,        12,     2,      177,        217,        13,     17,     161,        232,        29,     16,     160,    248,
                30,     1,      144,    233,        14,     0,      145,        249,        15,     55,     129,        138,        31,     39,     128,    139,
                40,     54,     243,    154,        56,     37,     242,        171,        57,     38,     226,        155,        41,     53,     227,    170,
                42,     67,     211,    205,        58,     52,     210,        186,        59,     36,     194,        187,        43,     35,     195,    203,
                44,     51,     179,    202,        60,     50,     178,        218,        61,     49,     162,        234,        45,     34,     163,    219,
                46,     33,     147,    235,        62,     48,     146,        250,        63,     32,     130,        251,        47,     87,     131,    140,
                88,     22,     244,    152,        72,     6,      245,        153,        73,     70,     229,        157,        89,     86,     228,    156,
                90,     85,     212,    172,        74,     71,     213,        141,        75,     83,     197,        204,        91,     84,     196,    188,
                92,     69,     180,    173,        76,     68,     181,        189,        77,     81,     165,        236,        93,     66,     164,    221,
                94,     82,     148,    220,        78,     80,     149,        252,        79,     65,     133,        237,        95,     64,     132,    253,
                104,    118,    247,    158,        120,    103,    246,        143,        121,    119,    230,        142,        105,    102,    231,    174,
                106,    117,    215,    159,        122,    101,    214,        175,        123,    116,    198,        190,        107,    100,    199,    191,
                108,    99,     183,    207,        124,    115,    182,        206,        125,    114,    166,        222,        109,    97,     167,    239,
                110,    96,     151,    255,        126,    112,    150,        254,        127,    98,     134,        223,        111,    113,    135,    238
        };
#else
		//u16 remap_array [256] = {
		u8 remap_array [256] = {
				24, 	96, 	240, 	255, 	8, 		112,	241,	254,	9,		113,	225,	238,	25,		97,		224,	239,
				26,		98,		208,	223,	10,		114,	209,	222,	11,		115,	193,	206,	27,		99,		192,	207,
				28,		100,	176,	191,	12,		116,	177,	190,	13,		117,	161,	174,	29,		101,	160,	175,
				30,		102,	144,	159,	14,		118,	145,	158,	15,		119,	129,	142,	31,		103,	128,	143,
				40,		80,		243,	252,	56,		64,		242,	253,	57,		65,		226,	237,	41,		81,		227,	236,
				42,		82,		211,	220,	58,		66,		210,	221,	59,		67,		194,	205,	43,		83,		195,	204,
				44,		84,		179,	188,	60,		68,		178,	189,	61,		69,		162,	173,	45,		85,		163,	172,
				46,		86,		147,	156,	62,		70,		146,	157,	63,		71,		130,	141,	47,		87,		131,	140,
				88,		32,		244,	251,	72,		48,		245,	250,	73,		49,		229,	234,	89,		33,		228,	235,
				90,		34,		212,	219,	74,		50,		213,	218,	75,		51,		197,	202,	91,		35,		196,	203,
				92,		36,		180,	187,	76,		52,		181,	186,	77,		53,		165,	170,	93,		37,		164,	171,
				94,		38,		148,	155,	78,		54,		149,	154,	79,		55,		133,	138,	95,		39,		132,	139,
				104,	16,		247,	248,	120,	0,		246,	249,	121,	1,		230,	233,	105,	17,		231,	232,
				106,	18,		215,	216,	122,	2,		214,	217,	123,	3,		198,	201,	107,	19,		199,	200,
				108,	20,		183,	184,	124,	4,		182,	185,	125,	5,		166,	169,	109,	21,		167,	168,
				110,	22,		151,	152,	126,	6,		150,	153,	127,	7,		134,	137,	111,	23,		135,	136
		};
#endif
#else
		u16 remap_array [256];
		InitRemap(remap_array);
		//for (Status = 0; Status<256; Status++) remap_array[Status] = Status;
#endif
#endif
	/*******************************************************/
	/*
	u8 test_data[256];
	u16 index;
	for(index=0;index<256;index++){
		test_data[index] = index;
		xil_printf("data:%d\r\n",test_data[index]);
	}
	*/
	/*******************************************************/
	// now, we need to put remap_array to remap RAM first.
	u8 remap_array_r[256];
	//Remap_Init(test_w);
	//when PH mode is implemented in FPGA, the order of remap table is different.
	Remap_Reorder(remap_array);
	Remap_Write(remap_array);
	//Remap_Write(test_data);
	Remap_Read(remap_array_r);
	char remap_check=0;
	remap_check = Remap_Check(remap_array,remap_array_r);
	//remap_check = Remap_Check(test_data,remap_array_r);
	if(remap_check < 0)
		xil_printf("Remap check result: Incorrect!\n\r");
	else
		xil_printf("Remap check result: Correct!\n\r");
	//use MB for IM_fifo intialization
	IMFIFO_MB_CTRL(AXI_HS_IM_RAM_ADDR);
	UpdateGPIO();

	struct ip4_addr ipaddr, netmask, gw;
	//struct ip4_addr host_ipaddr;

	xil_printf("PANOSETI Quadrant board UDP\n\r");

	echo_netif = &server_netif;
#if defined (__arm__) && !defined (ARMR5)
#if XPAR_GIGE_PCS_PMA_SGMII_CORE_PRESENT == 1 || XPAR_GIGE_PCS_PMA_1000BASEX_CORE_PRESENT == 1
	ProgramSi5324();
	ProgramSfpPhy();
#endif
#endif

	init_platform();
#if LWIP_DHCP==1
    ipaddr.addr = 0;
	gw.addr = 0;
	netmask.addr = 0;
#else
	/* initialize IP addresses to be used */
	IP4_ADDR(&ipaddr,  192, 168,   1, 10);
	IP4_ADDR(&netmask, 255, 255, 0xfc,  0);
	IP4_ADDR(&gw,      192, 168,   1,  1);
	IP4_ADDR(&host_ipaddr,      192, 168,   1,  100);
#endif	
#ifdef READ_IP_ADDR_FROM_J3
	u32 switch_val = (XGpio_DiscreteRead(&Gpio, GPIO_IN_CHAN) & 0x01);
	if (switch_val)
		{
			board_location = 0x1235;
			IP4_ADDR(&ipaddr,  192, 168,   1, 11);
			mac_ethernet_address[5] = 0x02;
		}
	else
		{
			IP4_ADDR(&ipaddr,  192, 168,   1, 11);
			board_location = 0x1234;
			mac_ethernet_address [5] = 0x02;
		}
#else
	board_location = (XGpio_DiscreteRead(&Gpio, GPIO_IN_CHAN) & 0x3ff);
	IP4_ADDR(&ipaddr, 192, 168, board_location>>8, board_location & 0xff);
#endif
	//check the board pos on mobo, quabo1/2/3 don't need to wait for WR spi operation
	xil_printf("board_loc=%d\r\n",(board_location) & 0x03);
	if((board_location & 0x03) == 0){
		Is_quabo0 = 1;
		xil_printf("This is quabo0!\r\n");
	}
	else{
		Is_quabo0 = 0;
		xil_printf("This is NOT quabo0!\r\n");
	}
	//print_app_header();

	lwip_init();
	//wait for WR startup
	for (delay = 0; delay < 65535; delay++);
	/* the mac address of the board. this should be unique per board */
	unsigned char flash_uid[8];

	gpio_sel_mb();
	flash_read_uid(flash_uid);
	gpio_sel_wr();
	unsigned char mac_ethernet_address[6] ={0x00,flash_uid[5],flash_uid[4],flash_uid[3],flash_uid[2],flash_uid[1]};

	//unsigned char mac_ethernet_address[] ={ 0x00, 0x0a, 0x35, 0x00, 0x01, 0x03 };

	xil_printf("mac_address = %x %x %x %x %x %x\r\n",mac_ethernet_address[0],mac_ethernet_address[1],mac_ethernet_address[2],
			                                         mac_ethernet_address[3],mac_ethernet_address[4],mac_ethernet_address[5]);
  	/* Add network interface to the netif_list, and set it as default */
	if (!xemac_add(echo_netif, &ipaddr, &netmask,
						&gw, mac_ethernet_address,
						PLATFORM_EMAC_BASEADDR)) {
		xil_printf("Error adding N/W interface\n\r");
		return -1;
	}
	//if this is not the last quabo on mobo, active the second eth core
	//if(((board_location) & 0x03) != 3)
	EthCore_Init(XPAR_AXI_ETHERNET_1_BASEADDR);
	netif_set_default(echo_netif);
	/* Register WR SPI access Interrupt handler */
	XIntc_RegisterHandler(XPAR_INTC_0_BASEADDR,
				WR_INTERRUPT_INTR,
				(XInterruptHandler)WR_int_callback,
				0);
	/* now enable interrupts */
	platform_enable_interrupts();

	/* specify that the network if is up */
	netif_set_up(echo_netif);

#if (LWIP_DHCP==1)
	/* Create a new DHCP client for this interface.
	 * Note: you must call dhcp_fine_tmr() and dhcp_coarse_tmr() at
	 * the predefined regular intervals after starting the client.
	 */
	dhcp_start(echo_netif);
	dhcp_timoutcntr = 24;

	while(((echo_netif->ip_addr.addr) == 0) && (dhcp_timoutcntr > 0))
		xemacif_input(echo_netif);

	if (dhcp_timoutcntr <= 0) {
		if ((echo_netif->ip_addr.addr) == 0) {
			xil_printf("DHCP Timeout\r\n");
			xil_printf("Configuring default IP of 192.168.1.10\r\n");
			IP4_ADDR(&(echo_netif->ip_addr),  192, 168,   1, 10);
			IP4_ADDR(&(echo_netif->netmask), 255, 255, 255,  0);
			IP4_ADDR(&(echo_netif->gw),      192, 168,   1,  1);
		}
	}

	ipaddr.addr = echo_netif->ip_addr.addr;
	gw.addr = echo_netif->gw.addr;
	netmask.addr = echo_netif->netmask.addr;
#endif

	print_ip_settings(&ipaddr, &netmask, &gw);

	err_t err;

	/* create a udp socket for the command data */
	cmd_pcb = udp_new();
	if (!cmd_pcb) {
		xil_printf("Error creating PCB. Out of Memory\r\n");
		return -1;
	}
	/* bind to local address- we'll receive commands on this one */
	if ((err = udp_bind(cmd_pcb, &ipaddr, UDP_CMD_PORT)) != ERR_OK) {
		xil_printf("error on udp_bind: %x\n\r", err);
	}
	/* connect to PC command/housekeeping port*/
	/*
	err = udp_connect(cmd_pcb, &host_ipaddr, UDP_CMD_PORT);
	if (err != ERR_OK)
		xil_printf("error on udp_connect: %x\n\r", err);
	*/
	//register the receive data callback
	udp_recv(cmd_pcb, recv_callback, NULL);

	/* create a udp socket for the science data */
	/******************************************************/
	// sci_pcb is implemented in hardware
	/*
	sci_pcb = udp_new();
	if (!sci_pcb) {
		xil_printf("Error creating PCB. Out of Memory\r\n");
		return -1;
	}

	/* connect to PC science port */
	/*
	err = udp_connect(sci_pcb, &host_ipaddr, UDP_SCI_PORT);
	if (err != ERR_OK)
		xil_printf("error on udp_connect: %x\n\r", err);
	/*******************************************************/
	/* create a udp socket for the housekeeping data */
	hk_pcb = udp_new();
	if (!hk_pcb) {
		xil_printf("Error creating PCB. Out of Memory\r\n");
		return -1;
	}

	/* connect to PC housekeeping port */
	err = udp_connect(hk_pcb, &host_ipaddr, UDP_HK_PORT);
	if (err != ERR_OK)
		xil_printf("error on udp_connect: %x\n\r", err);

	//This is for getting dst mac address
	struct eth_addr dst_mac;
	struct eth_addr *dst_mac_ptr = &dst_mac;
	ip4_addr_t *dst_ip_ptr = &host_ipaddr;
	char mac_timeout;
	mac_timeout = GetMacAddress(echo_netif, dst_ip_ptr, &dst_mac_ptr);
	if(mac_timeout < 0)
		xil_printf("Timeout of looking for mac address: %d\r\n", mac_timeout);
	else
		xil_printf("Get mac address successfully!\r\n");

	//print board loc
	xil_printf("board_loc = %x %x\r\n", (board_location & 0xff),
										(board_location>>8));
	//configure udp header for HS-IM packets
	//the default im mac/ip is the host mac/ip
	char tmp;
	memcpy(im_mac_ptr->addr,dst_mac_ptr->addr, 6);
	im_ipaddr = host_ipaddr;
	ethpacketheader_key.board_loc[0] = (board_location & 0xff);
	ethpacketheader_key.board_loc[1] = (board_location>>8);
	ethpacketheader_key.src_ip[2] = (board_location>>8);
	ethpacketheader_key.src_ip[3] = (board_location & 0xff);
	ethpacketheader_key.dst_ip[0] = ((u8_t*)(&(im_ip_ptr)->addr))[0];
	ethpacketheader_key.dst_ip[1] = ((u8_t*)(&(im_ip_ptr)->addr))[1];
	ethpacketheader_key.dst_ip[2] = ((u8_t*)(&(im_ip_ptr)->addr))[2];
	ethpacketheader_key.dst_ip[3] = ((u8_t*)(&(im_ip_ptr)->addr))[3];
	memcpy(ethpacketheader_key.src_mac, mac_ethernet_address, 6);
	memcpy(ethpacketheader_key.dst_mac, im_mac_ptr->addr, 6);
	tmp = Panoseti_EthPacketHeader_Init(AXI_HS_IM_RAM_ADDR,&ethpacketheader_key,IM_PACKET_VER);
	if(tmp == 0)
			xil_printf("udp header for HS-IM is configured successfully!\r\n");
	else
			xil_printf("fail to configure udp header!\r\n");
	xil_printf("IM Packets info:\r\n");
	print_packet_info(ethpacketheader_key);
	SET_PACKET_VER(AXI_HS_IM_RAM_ADDR, IM_PACKET_VER);

	//configure udp header for HS-PH packets
	//the default ph mac/ip is the host mac/ip
	memcpy(ph_mac_ptr->addr,dst_mac_ptr->addr, 6);
	ph_ipaddr = host_ipaddr;
	ethpacketheader_hsph.board_loc[0] = (board_location & 0xff);
	ethpacketheader_hsph.board_loc[1] = (board_location>>8);
	ethpacketheader_hsph.src_ip[2] = (board_location>>8);
	ethpacketheader_hsph.src_ip[3] = (board_location & 0xff);
	ethpacketheader_hsph.dst_ip[0] = ((u8_t*)(&(ph_ip_ptr)->addr))[0];
	ethpacketheader_hsph.dst_ip[1] = ((u8_t*)(&(ph_ip_ptr)->addr))[1];
	ethpacketheader_hsph.dst_ip[2] = ((u8_t*)(&(ph_ip_ptr)->addr))[2];
	ethpacketheader_hsph.dst_ip[3] = ((u8_t*)(&(ph_ip_ptr)->addr))[3];
	memcpy(ethpacketheader_hsph.src_mac, mac_ethernet_address, 6);
	memcpy(ethpacketheader_hsph.dst_mac, ph_mac_ptr->addr, 6);

	tmp = Panoseti_EthPacketHeader_Init(AXI_HS_PH_RAM_ADDR,&ethpacketheader_hsph,PH_PACKET_VER);
		if(tmp == 0)
				xil_printf("udp header for HS-PH is configured successfully!\r\n");
		else
				xil_printf("fail to configure udp header!\r\n");
	xil_printf("PH Packets info:\r\n");
	print_packet_info(ethpacketheader_key);
	SET_PACKET_VER(AXI_HS_PH_RAM_ADDR, PH_PACKET_VER);

	//Set the HVs to 0.  Need to do this to make the VREF input of the AD5686 behave properly
	Set_HV(HV_settings);
	//Set up the LTC2170 in 1-lane, 12-bit mode
	SetupLTC2170();

	//Pulse the ET_clk_reset line
	ET_clk_reset = 1;
	UpdateGPIO();
	for (delay = 0; delay < 1000; delay++);
	ET_clk_reset = 0;
	UpdateGPIO();

	//Read the firmware ID
	get_FWID();
	/* receive and process packets */
	xil_printf("Ready to go!\r\n");
	while (1)
	{
		xemacif_input(echo_netif);
		if (TcpFastTmrFlag)
		{
			//This gets called about every 250ms
			TcpFastTmrFlag = 0;
			elapsed_time++;
			if (elapsed_time & 0x01)  //convert every other time
			{
				u16 val = GetHouseKeeping();
				//Since we read the data from channel n-1 when we write address n, must compensate here
				s8 array_addr = hkadc_channel - 1;
				if (array_addr == -1) array_addr = 15;
				if (val != -1) hkadc_array[array_addr] = val;
				hkadc_channel++;
				if (hkadc_channel == 16) hkadc_channel = 0;
				GetTMP125();
				//we get shutter status here, and the status will be sent out in HK packets
				Get_shutter_status();
			}
			if ((elapsed_time & 0xf) == 0) //every sixteen ticks, about every 4 sec
			{
				hk_timer++;
				if ((hk_interval != 0) && (hk_timer == hk_interval))
				{
					hk_timer = 0;
					SendHouseKeeping();
				}
			}
		}
		//Check the PH_FIFO if in PH mode and a packet has come in
		//if (((acq_mode & 0xf) == ACQ_MODE_PH) && (XLlFifo_iRxOccupancy(&PH_Fifo)))
		if ((acq_mode & 0xf) == ACQ_MODE_PH)
		{//code1
			//it's going to be implemented in FPGA
			if ((acq_mode & 0x10) == 0)
				BL_Switch(1);
			else
				BL_Switch(0);
		}
		else if ((acq_mode & 0xf) == ACQ_MODE_IM)
		{
				//It's implemented in FPGA
		}
		else if(((acq_mode & 0xf) == ACQ_MODE_HS_IM) || ((acq_mode & 0xf) == ACQ_MODE_HS_IM_8BIT))		//High Speed IM
		{//code2
			//it's going to be implemented in FPGA
			if ((acq_mode & 0x10) == 0)
				BL_Switch(1);
			else
				BL_Switch(0);
		}
		else if ((acq_mode & 0xf) == ACQ_MODE_IM_8BIT)
		{
				//It's implemented in FPGA
		}
	}
	/* never reached */
	cleanup_platform();
	return 0;
}


void
recv_callback(void *arg, struct udp_pcb *tpcb,struct pbuf *p, struct ip4_addr *addr, u16_t port)
{
		/************************************************************/
		//We need to connect the socket to the remote ip here.
		err_t err;
		//print_ip("remote_ip:",addr);
		host_ipaddr = *addr;
		host_cmdport = port;
		print_ip("remote_ip:",&host_ipaddr);
		//xil_printf("port:%d\r\n",host_cmdport);
		/************************************************************/
		xil_printf("Got one, packet number %d\n\r", recvd_pkt_number);
		//MicroBlaze is Little-Endian
		recvd_pkt_number++;
		//A byte pointer to the payload
		u8 * bptr;
		bptr = (u8 *) (p->payload);
		//Number of bytes in the payload
		u16 cmd_len = (u16)(p->len);
		xil_printf("cmd_len: %d\r\n",cmd_len);
		//Copy the payload to a new array to guarantee that it starts on a u8, u16, u32 boundary
		u32* newptr;
		newptr = (u32*)malloc((size_t) cmd_len);
		memcpy(newptr, bptr, cmd_len);
		//Reserve an array to store the data read back from the MAROCs
		u32 readback[104];

		//The first byte determines what kind of command
		u8 byte0 = *(bptr);
		if ((byte0 & 0x7f) == 0x01)   //Load Marocs
		{
			//Recast the byte pointer to a u32 pointer for each of the chip data.  Set mask to 1111 to write all chips
			//Set_MAROC_registers(0x0f, (u32*)(bptr+4), (u32*)(bptr+132), (u32*)(bptr+260), (u32*)(bptr+388), readback);
			Set_MAROC_registers(0x0f, newptr+1, newptr+33, newptr+65, newptr+97, readback);
#ifdef VERBOSE
		int i;
		for (i = 0; i<104; i++) xil_printf("%x\n",readback[i]);
#endif
		}

		if ((byte0 & 0x7f) == 0x02)   //Set HVs
		{
			Set_HV((u16*)(bptr+2));
		}
		if ((byte0 & 0x7f) == 0x03)   //Set Acquisition mode and interval
		{
			Set_Acquisition((u16*)(bptr+2));
		}
		if ((byte0 & 0x7f) == 0x04)   //System resets
		{
			//not using argument at this point
			ResetSys( *(u16*)(bptr+2));
		}
		if ((byte0 & 0x7f) == 0x05)   //
		{
			//An array of ints for data passed back from the focus routine
			int stats [4] ;
			ENDZONESIZE = (u16)(*(u16*)(bptr+10));
			BACKOFF = (u16)(*(u16*)(bptr+12));
			STEPONTIME = (u16)(*(u16*)(bptr+14));
			STEPOFFTIME = (u16)(*(u16*)(bptr+16));
			set_focus((u16)(*(u16*)(bptr+4)), stats);
			SendStepperData(stats);
			//SetStepper((s16)*((u16*)(bptr+4)));
			//shutter_power = (*(bptr+6) & 0x01);
			//shutter_open = ((*(bptr+6) & 0x02) == 0x02);
			focus_limits_on = ((*(bptr+6) & 0x04) == 0x04);
			fan_speed = (*(bptr+8) & 0x0f);
			//OK to write the GPIO again even if the stepper is in motion
			UpdateGPIO_mech(0);
		}
		if ((byte0 & 0x7f) == 0x06)   //Channel Mask
		{
			SetChannelMask(bptr+4);
		}
		if (byte0 == 0x07)   //BL adjust
		{
			Status = PH_BL_Init(ph_baseline_array);
			if (Status != 0) xil_printf("BaseLine Cal Failed\n");
		}
		if((byte0 & 0x7f)==0x08)
		{
			shutter_command = (*(bptr+1)&0x01);
			UpdateGPIO_mech(0);
		}
		if((byte0 & 0x7f)==0x09) //led flasher selection
		{
			led_flasher_sel = (*(bptr+1)&0x01);
			UpdateGPIO();
		}
		if((byte0 & 0x7f)==0x0a) //ip addresses for ph and im packets
		{
			// the first 4 bytes are the ip address for ph packets
			IP4_ADDR(&ph_ipaddr,*(bptr+1),*(bptr+2),*(bptr+3),*(bptr+4));
			// the next 4 bytes are the ip address for im packets
			IP4_ADDR(&im_ipaddr,*(bptr+5),*(bptr+6),*(bptr+7),*(bptr+8));
			print_ip("ph_ip: ", ph_ip_ptr);
			print_ip("im_ip: ", im_ip_ptr);
			char mac_timeout;
			u8 default_mac[6] = {0xff,0xff,0xff,0xff,0xff,0xff};
			//get mac address for ph packets
			mac_timeout = GetMacAddress(echo_netif, ph_ip_ptr, &ph_mac_ptr);
			if(mac_timeout < 0)
			{
				xil_printf("Timeout of looking for mac address of ph packets: %d\r\n", mac_timeout);
				memcpy(ph_mac_ptr->addr, default_mac, 6);
			}
			xil_printf("ph_mac = %x %x %x %x %x %x \r\n",	ph_mac_ptr->addr[0],
															ph_mac_ptr->addr[1],
															ph_mac_ptr->addr[2],
															ph_mac_ptr->addr[3],
															ph_mac_ptr->addr[4],
															ph_mac_ptr->addr[5]);
			//get mac address for im packets
			mac_timeout = GetMacAddress(echo_netif, im_ip_ptr, &im_mac_ptr);
			if(mac_timeout < 0)
			{
				xil_printf("Timeout of looking for mac address of im packets: %d\r\n", mac_timeout);
				memcpy(im_mac_ptr->addr, default_mac, 6);
			}
			xil_printf("im_mac = %x %x %x %x %x %x \r\n",	im_mac_ptr->addr[0],
															im_mac_ptr->addr[1],
															im_mac_ptr->addr[2],
															im_mac_ptr->addr[3],
															im_mac_ptr->addr[4],
															im_mac_ptr->addr[5]);
			//reply to the host computer
			hk_pbuf = pbuf_alloc(PBUF_TRANSPORT, 12, PBUF_RAM);
			if (!hk_pbuf) {
				xil_printf("error allocating pbuf to send\r\n");
				return;
			}
			char * hk_payload_ptr = hk_pbuf->payload;
			memcpy(hk_payload_ptr, ph_mac_ptr->addr, 6);
			memcpy(hk_payload_ptr+6, im_mac_ptr->addr, 6);
			err_t err = udp_sendto(cmd_pcb, hk_pbuf, &host_ipaddr, host_cmdport);
			if (err != ERR_OK) {
				xil_printf("Error on command udp_send: %d\r\n", err);
				pbuf_free(hk_pbuf);
				return;
				}
			pbuf_free(hk_pbuf);
		}
		if((byte0 & 0x7f) == 0x0b)
		{
			// the first 4 bytes are the ip address for hk packets
			IP4_ADDR(&host_ipaddr,*(bptr+1),*(bptr+2),*(bptr+3),*(bptr+4));
			print_ip("hk_ip: ", &host_ipaddr);
			err = udp_connect(hk_pcb, &host_ipaddr, UDP_HK_PORT);
			if (err != ERR_OK)
				xil_printf("error on udp_connect: %x\n\r", err);
		}
		if ((byte0 & 0x7f) == 0x0c)
		{	
			xil_printf("Read SW PH\r\n");
			Status =Read_SW_PH();
			if(Status != 0) xil_printf("SW PH data can't be read\r\n");
		}
		if((byte0 & 0x7f) == 0x0d)
		{
			xil_printf("Write BL Data\r\n");
			Status = Write_BL((u16*)(bptr+2));
			if(Status < 0)xil_printf("BL data can't be written into FPGA memory\r\n");
		}
		if((byte0 & 0x7f) == 0x0e)
		{
			SetGOEMask(bptr+4);
		}
		if((byte0 & 0x7f) == 0x0f)
		{
			Software_PPS();
		}
		if((byte0 & 0x7f) == 0x10)
		{
			ext_pps_io = (*(bptr+1)&0x01);
			UpdateGPIO();
		}
		if((byte0 & 0x7f) == 0x11)	//pps_cleaner hold: byte 1 bit 0, 1 = hold, 0 = release
		{
			pps_cleaner_hold = (*(bptr+1)&0x01);
			UpdateGPIO_mech(0);
		}
		if((byte0 & 0x7f) == 0x12)	//shutter override (D21 on the shutter board): byte 1 bit 0, 1 = high, 0 = low
		{
			shutter_override = (*(bptr+1)&0x01);
			UpdateGPIO_mech(0);
		}
		if ((byte0 & 0x80) == 0x80)  //Echo the packet
		{
			//struct pbuf *hk_pbuf;
			hk_pbuf = pbuf_alloc(PBUF_TRANSPORT, cmd_len, PBUF_RAM);
			if (!hk_pbuf) {
				xil_printf("error allocating pbuf to send\r\n");
				return;
			}
			else if ((byte0 & 0x7f) == 0x01)
			{
				//The Set Marocs command; we want to send back the data read from the chips
				//The 32b words come back interleaved ASIC0[0], ASIC1[0], ASIC2[0], ASIC3[0], ASIC0[0], ...
				//We will de-interleave them so they match the data sent out
				//First, copy the first 4B of the command
				char * hk_payload_ptr = hk_pbuf->payload;
				memcpy(hk_payload_ptr, (char*)bptr, 4);
				//Then, copy one word from each ASIC to its proper place
				int i;
				for (i = 0; i < 26; i++)
					{
					memcpy(hk_payload_ptr + 4 + 4*i, readback+4*i,4);
					memcpy(hk_payload_ptr + 132 + 4*i, readback+4*i+1,4);
					memcpy(hk_payload_ptr + 260 + 4*i, readback+4*i+2,4);
					memcpy(hk_payload_ptr + 388 + 4*i, readback+4*i+3,4);
					}

			}
			else
			{
				//Copy the command payload
				char * hk_payload_ptr = hk_pbuf->payload;
				memcpy(hk_payload_ptr, (char*)bptr, cmd_len);
			}
			//err_t err = udp_send(cmd_pcb, hk_pbuf);
			err_t err = udp_sendto(cmd_pcb, hk_pbuf, &host_ipaddr, host_cmdport);
			if (err != ERR_OK) {
				xil_printf("Error on command udp_send: %d\r\n", err);
				pbuf_free(hk_pbuf);
				return;
			}
			pbuf_free(hk_pbuf);
		}

		if (byte0 == 0x20)  //Get housekeeping data
		{
			hk_interval = *(bptr+1);
			hk_timer = 0;
			SendHouseKeeping();
		}
		free(newptr);
		pbuf_free(p);
		return;
}
void
print_ip(char *msg, struct ip4_addr *ip)
{
	print(msg);
	xil_printf("%d.%d.%d.%d\n\r", ip4_addr1(ip), ip4_addr2(ip),
			ip4_addr3(ip), ip4_addr4(ip));
}
void
print_ip_settings(struct ip4_addr *ip, struct ip4_addr *mask, struct ip4_addr *gw)
{

	print_ip("Board IP: ", ip);
	print_ip("Netmask : ", mask);
	print_ip("Gateway : ", gw);
}

//Write the 829-bit serial setup data to the MAROC chip(s).  Read back the data and fill the out_ptr array
//Bits 3:0 of chip_mask indicate which chip(s) to write- a 1 in each position writes that chip
//All chips are written in parallel, so must supply data for all four even if some are masked
// (that data will be unused for the masked chips)
//Data read back will be put in a u32 array and needs to be de-interleaved at a higher level
void Set_MAROC_registers(u8 chip_mask, u32* chip0, u32* chip1, u32* chip2, u32* chip3, u32* out_ptr)
{
	/*
	 * The interface to the IP block:
	wire [31:0] par_data_in = slv_reg0;
	wire SC_reset = slv_reg2[0];
	wire maroc_reset = slv_reg2[1];
	wire wr_par_data = slv_reg2[2];
	wire rd_par_data = slv_reg2[3];
	wire [3:0] chan_enable = slv_reg2[7:4];
	wire SC_go = slv_reg2[8];
	and slv_reg1 is the par_data_out
	 *
	 */
#define MAROC_SC_GO_PW 10
#define MAROC_SC_WAIT_TIL_DONE 1000000
	volatile u32 delay;
	//Reset the logic
	u32 val2write;
	Xil_Out32(MAROC_SC + 8, 0x01);
	Xil_Out32(MAROC_SC + 8, 0x0);
	//We need to interleave the data on a u32 basis: chip0, chip1, chip2, chip3, chip0, ..., 104 u32s for each
	int ii;
	for (ii = 0; ii < 104; ii++)
	{
		val2write = *chip0;
		Xil_Out32(MAROC_SC, *chip0++);
		//Pulse the wr_par_data line
		Xil_Out32(MAROC_SC + 8, 0x04);
		Xil_Out32(MAROC_SC + 8, 0x0);
		Xil_Out32(MAROC_SC, *chip1++);
		Xil_Out32(MAROC_SC + 8, 0x04);
		Xil_Out32(MAROC_SC + 8, 0x0);
		Xil_Out32(MAROC_SC, *chip2++);
		Xil_Out32(MAROC_SC + 8, 0x04);
		Xil_Out32(MAROC_SC + 8, 0x0);
		Xil_Out32(MAROC_SC, *chip3++);
		Xil_Out32(MAROC_SC + 8, 0x04);
		Xil_Out32(MAROC_SC + 8, 0x0);
	}
	//Now the data should be all loaded up; pulse the Reset_SC to the MAROCs bit
	/*
	val2write = (chip_mask<<4) | 0x02;
	Xil_Out32(MAROC_SC + 8, val2write);
	for (delay = 0; delay < MAROC_SC_GO_PW; delay++);
	val2write = chip_mask<< 4;
	Xil_Out32(MAROC_SC + 8, val2write);
	*/
	//And pulse the GO bit
	Xil_Out32(MAROC_SC + 8, (chip_mask<< 4) | 0x100);
	for (delay = 0; delay < MAROC_SC_GO_PW; delay++);
	Xil_Out32(MAROC_SC + 8, (chip_mask<< 4));
	//Now wait here til done, so we don't clobber the bitstream with another write or something
	for (delay = 0; delay < MAROC_SC_WAIT_TIL_DONE; delay++);
	//Now read back that data that came out of the MAROCs, should be in the FIFO
	//The first four words are junk
	for (ii = 0; ii < 108; ii++)
	{
		//pulse the rd_par_data line
		Xil_Out32(MAROC_SC + 8, 0x08);
		Xil_Out32(MAROC_SC + 8, 0x0);
		//Store the data
		if (ii>=4) *out_ptr++ = Xil_In32(MAROC_SC + 4);
	}

	return;
}

//Set the high voltage- takes a pointer to four 16-bit values
void Set_HV(u16* data_ptr)
{
	//Enable HV
	hv_rstb = 1;
	UpdateGPIO();
	//The AD5686 DAC takes a 24b input word {C[3:0], A[3:0], D[15:0]}:
	//C = 4'b0011 for "write DAC and update output
	//A = one-hot address, = 1, 2, 4, 8
	//D = data
	XSpi_Abort(&Spi);
	//Data stable on falling edge for AD5686
	XSpi_SetOptions(&Spi, XSP_MASTER_OPTION | XSP_MANUAL_SSELECT_OPTION | XSP_CLK_ACTIVE_LOW_OPTION);
	//u8 SendBuf[3];
	u8 ii;
	//volatile u32 delay;
	u16 value;
	for (ii = 0; ii < 4; ii++)
	{
		value = *(data_ptr + ii);
		HV_settings[ii] = value;

		SPI_chan_mask = HV_DAC_SPI_MASK;
		//Data to write to the device
		SPI_TxBuf[0] = 0x30 | (1<<ii);
		SPI_TxBuf[1] = (u8)(value >> 8);
		SPI_TxBuf[2] = value & 0xff;
		SPI_bytes_to_send = 3;
		//This will be cleared in the interrupt routine
		SPI_flag = 1;
		//This arms the interrupt logic
		wr_int_arm = 1;
		spi_sel = 0;
		UpdateGPIO();
		//wait for it to be cleared
		while (SPI_flag);
	}


}

//Set the acquisition mode, stim parameters, etc
/*The maroc_dc interface:
wire inhibit_PH_write = slave_reg8[16];
wire sw_trig = slave_reg8[15];
wire [3:0] adc_clk_phase_sel =  slave_reg8[14:11];
wire [1:0] acqmode = slave_reg8[10:9]; //00 for none, 01 for PH, 10 for IM
wire [264:0] trigger_mask = {slave_reg8[8:0],
                            slave_reg7,
                            slave_reg6,
                            slave_reg5,
                            slave_reg4,
                            slave_reg3,
                            slave_reg2,
                            slave_reg1,
                            slave_reg0};
wire [7:0] frame_interval = slave_reg9[7:0];
wire [7:0] hold1_delay = slave_reg9[15:8];
wire [7:0] hold2_delay = slave_reg9[23:16];
wire [7:0] ph_stop_chan = slave_reg9[30:24];
wire counter_reset = slave_reg9[31];
 */
void Set_Acquisition(u16* dataptr)
{
	volatile u32 delay;
	//Get the value of slv_reg8- we need to preserve the mask bits
	u32 regval = Xil_In32(MAROC_DC + 32) & 0x1ff;

	acq_mode = *dataptr++ & 0xff;
	//u8 acq_int = *dataptr++ & 0xff;
	u16 acq_int = *dataptr++; //16 bit acq_int
	u8 hold1 = *dataptr++ & 0xf;
	u8 hold2 = *dataptr++ & 0xf;
#ifdef HW_GTV08
	u8 adcclkph = *dataptr++ & 0xf;
#else
	u8 adcclkph = *dataptr++ & 0x7;
#endif
#ifdef ADCCLKPHASE
	adcclkph = ADCCLKPHASE;
#endif
	stop_channel = *dataptr++ & 0xff;
	if (stop_channel>MAX_STOP_CHANNEL)stop_channel = MAX_STOP_CHANNEL;
	stim_on = *dataptr++ & 0xff;
	stim_level = *dataptr++ & 0xff;
	stim_rate = *dataptr++ & 0x7;

	dataptr++;
	flash_rate = *dataptr++ & 0x7;
	flash_level = *dataptr++ & 0x1f;
	flash_width = *dataptr++ & 0xf;

	UpdateGPIO();
	//regval = acq_int | (hold1<<8) | (hold2<<16) | (stop_channel<<24);
	regval = (hold1<<8) | (hold2<<16) | (stop_channel<<24);
	Xil_Out32(MAROC_DC + 36, regval);
	regval = acq_int;
	Xil_Out32(MAROC_DC + 40, regval);//acq_int is in slave_reg10[15:0] now
	//Get the value of slv_reg8- we need to preserve the mask bits
	regval = Xil_In32(MAROC_DC + 32) & 0x1ff;
#ifdef HW_GTV08
	regval = regval | ((acq_mode & 0x3)<<9) | (adcclkph<<11) | ((acq_mode & 0x80)<<9);
	//regval = ((acq_mode & 0x3)<<9) | (adcclkph<<11) | ((acq_mode & 0x80)<<9);
#else
	regval = regval | ((acq_mode & 0x3)<<9) | (adcclkph<<11) | ((acq_mode & 0x80)<<8);
#endif
	//Set acq_mode to zero
	Xil_Out32(MAROC_DC + 32, regval & 0xfffff9ff);
	//Wait for any acquisition to end
	for (delay = 0; delay < 1000; delay++);
	//Reset the FIFO
	if (acq_mode == ACQ_MODE_PH)
	{
		IMFIFO_MB_CTRL(AXI_HS_IM_RAM_ADDR);
		//XLlFifo_RxReset(&PH_Fifo);

		//configure HS-PH
		//set acq_mode first
		char tmp = -1;
		SET_ACQ_MODE(AXI_HS_PH_RAM_ADDR, acq_mode);
		//write the ip, mac and other info to ram
		ethpacketheader_hsph.dst_ip[0] = ((u8_t*)(&(ph_ip_ptr)->addr))[0];
		ethpacketheader_hsph.dst_ip[1] = ((u8_t*)(&(ph_ip_ptr)->addr))[1];
		ethpacketheader_hsph.dst_ip[2] = ((u8_t*)(&(ph_ip_ptr)->addr))[2];
		ethpacketheader_hsph.dst_ip[3] = ((u8_t*)(&(ph_ip_ptr)->addr))[3];
		memcpy(ethpacketheader_hsph.dst_mac, ph_mac_ptr->addr, 6);
		ethpacketheader_hsph.acqmode = acq_mode;
		ethpacketheader_hsph.total_len = 556;
		ethpacketheader_hsph.length = 536;
		//udp checksum part should be changed
		tmp = Panoseti_EthPacketHeader_Init(AXI_HS_PH_RAM_ADDR, &ethpacketheader_hsph, PH_PACKET_VER);
		IMFIFO_MB_CTRL(AXI_HS_PH_RAM_ADDR);
		xil_printf("High Speed PH MODE: %d\r\n", tmp);
		Panoseti_IMFIFO_Reset(AXI_HS_PH_RAM_ADDR);
		IMFIFO_FPGA_CTRL_16BIT(AXI_HS_PH_RAM_ADDR);
	}
	else if(acq_mode == ACQ_MODE_IM)
	{
		//set acq_mode first
		char tmp = -1;
		SET_ACQ_MODE(AXI_HS_IM_RAM_ADDR, acq_mode);
		//write the ip, mac and other info to ram
		ethpacketheader_key.dst_ip[0] = ((u8_t*)(&(im_ip_ptr)->addr))[0];
		ethpacketheader_key.dst_ip[1] = ((u8_t*)(&(im_ip_ptr)->addr))[1];
		ethpacketheader_key.dst_ip[2] = ((u8_t*)(&(im_ip_ptr)->addr))[2];
		ethpacketheader_key.dst_ip[3] = ((u8_t*)(&(im_ip_ptr)->addr))[3];
		memcpy(ethpacketheader_key.dst_mac, im_mac_ptr->addr, 6);
		ethpacketheader_key.acqmode = acq_mode;
		ethpacketheader_key.total_len = 556;
		ethpacketheader_key.length = 536;
		//udp checksum part should be changed
		tmp = Panoseti_EthPacketHeader_Init(AXI_HS_IM_RAM_ADDR, &ethpacketheader_key, IM_PACKET_VER);
		IMFIFO_MB_CTRL(AXI_HS_IM_RAM_ADDR);
		xil_printf("16-BIT IM MODE: %d\r\n",tmp);
		Panoseti_IMFIFO_Reset(AXI_HS_IM_RAM_ADDR);
		IMFIFO_FPGA_CTRL_16BIT(AXI_HS_IM_RAM_ADDR);
	}
	else if(acq_mode == ACQ_MODE_HS_IM)
	{
		char tmp = -1;
		//configure 16 bit HS-IM
		//set acq_mode first
		SET_ACQ_MODE(AXI_HS_IM_RAM_ADDR, acq_mode);
		//write the ip, mac and other info to ram
		ethpacketheader_key.dst_ip[0] = ((u8_t*)(&(im_ip_ptr)->addr))[0];
		ethpacketheader_key.dst_ip[1] = ((u8_t*)(&(im_ip_ptr)->addr))[1];
		ethpacketheader_key.dst_ip[2] = ((u8_t*)(&(im_ip_ptr)->addr))[2];
		ethpacketheader_key.dst_ip[3] = ((u8_t*)(&(im_ip_ptr)->addr))[3];
		memcpy(ethpacketheader_key.dst_mac, im_mac_ptr->addr, 6);
		ethpacketheader_key.acqmode = acq_mode;
		ethpacketheader_key.total_len = 556;
		ethpacketheader_key.length = 536;
		//udp checksum part should be changed
		tmp = Panoseti_EthPacketHeader_Init(AXI_HS_IM_RAM_ADDR, &ethpacketheader_key, IM_PACKET_VER);
		//we use MB to initialize IM_FIFO, then switch to fpga for getting data at high speed
		IMFIFO_MB_CTRL(AXI_HS_IM_RAM_ADDR);
		//XLlFifo_RxReset(&PH_Fifo);
		xil_printf("High Speed 16BIT-IM mode: %d\r\n", tmp);
		Panoseti_IMFIFO_Reset(AXI_HS_IM_RAM_ADDR);
		IMFIFO_FPGA_CTRL_16BIT(AXI_HS_IM_RAM_ADDR);

		//configure HS-PH
		//set acq_mode first
		SET_ACQ_MODE(AXI_HS_PH_RAM_ADDR, ACQ_MODE_PH);
		ethpacketheader_hsph.dst_ip[0] = ((u8_t*)(&(ph_ip_ptr)->addr))[0];
		ethpacketheader_hsph.dst_ip[1] = ((u8_t*)(&(ph_ip_ptr)->addr))[1];
		ethpacketheader_hsph.dst_ip[2] = ((u8_t*)(&(ph_ip_ptr)->addr))[2];
		ethpacketheader_hsph.dst_ip[3] = ((u8_t*)(&(ph_ip_ptr)->addr))[3];
		memcpy(ethpacketheader_hsph.dst_mac, ph_mac_ptr->addr, 6);
		ethpacketheader_hsph.acqmode = ACQ_MODE_PH;
		ethpacketheader_hsph.total_len = 556;
		ethpacketheader_hsph.length = 536;
		//udp checksum part should be changed
		tmp = Panoseti_EthPacketHeader_Init(AXI_HS_PH_RAM_ADDR, &ethpacketheader_hsph, PH_PACKET_VER);
		IMFIFO_MB_CTRL(AXI_HS_PH_RAM_ADDR);
		xil_printf("High Speed PH MODE: %d \r\n", tmp);
		Panoseti_IMFIFO_Reset(AXI_HS_PH_RAM_ADDR);
		IMFIFO_FPGA_CTRL_16BIT(AXI_HS_PH_RAM_ADDR);
	}
	else if(acq_mode == ACQ_MODE_IM_8BIT)
	{
		char tmp = -1;
		SET_ACQ_MODE(AXI_HS_IM_RAM_ADDR, acq_mode);
		//write the ip, mac and other info to ram
		ethpacketheader_key.dst_ip[0] = ((u8_t*)(&(im_ip_ptr)->addr))[0];
		ethpacketheader_key.dst_ip[1] = ((u8_t*)(&(im_ip_ptr)->addr))[1];
		ethpacketheader_key.dst_ip[2] = ((u8_t*)(&(im_ip_ptr)->addr))[2];
		ethpacketheader_key.dst_ip[3] = ((u8_t*)(&(im_ip_ptr)->addr))[3];
		memcpy(ethpacketheader_key.dst_mac, im_mac_ptr->addr, 6);
		ethpacketheader_key.acqmode = acq_mode;
		ethpacketheader_key.total_len = 300;
		ethpacketheader_key.length = 280;
		//udp checksum part should be changed
		tmp = Panoseti_EthPacketHeader_Init(AXI_HS_IM_RAM_ADDR, &ethpacketheader_key, IM_PACKET_VER);
		//we use MB to initialize IM_FIFO, then switch to fpga for getting data at high speed
		IMFIFO_MB_CTRL(AXI_HS_IM_RAM_ADDR);
		//XLlFifo_RxReset(&PH_Fifo);
		xil_printf("8-BIT IM MODE: %d\r\n", tmp);
		Panoseti_IMFIFO_Reset(AXI_HS_IM_RAM_ADDR);
		IMFIFO_FPGA_CTRL_8BIT(AXI_HS_IM_RAM_ADDR);
	}
	else if(acq_mode == ACQ_MODE_HS_IM_8BIT)
		{
			char tmp  =-1;
			//configure 8bit HS-IM
			//set acq_mode first
			SET_ACQ_MODE(AXI_HS_IM_RAM_ADDR, acq_mode);
			//write the ip, mac and other info to ram
			ethpacketheader_key.dst_ip[0] = ((u8_t*)(&(im_ip_ptr)->addr))[0];
			ethpacketheader_key.dst_ip[1] = ((u8_t*)(&(im_ip_ptr)->addr))[1];
			ethpacketheader_key.dst_ip[2] = ((u8_t*)(&(im_ip_ptr)->addr))[2];
			ethpacketheader_key.dst_ip[3] = ((u8_t*)(&(im_ip_ptr)->addr))[3];
			memcpy(ethpacketheader_key.dst_mac, im_mac_ptr->addr, 6);
			ethpacketheader_key.acqmode = acq_mode;
			ethpacketheader_key.total_len = 300;
			ethpacketheader_key.length = 280;
			//udp checksum part should be changed
			tmp = Panoseti_EthPacketHeader_Init(AXI_HS_IM_RAM_ADDR, &ethpacketheader_key, IM_PACKET_VER);
			//we use MB to initialize IM_FIFO, then switch to fpga for getting data at high speed
			IMFIFO_MB_CTRL(AXI_HS_IM_RAM_ADDR);
			//XLlFifo_RxReset(&PH_Fifo);
			xil_printf("High speed 8-BIT IM mode: %d\r\n", tmp);
			Panoseti_IMFIFO_Reset(AXI_HS_IM_RAM_ADDR);
			IMFIFO_FPGA_CTRL_8BIT(AXI_HS_IM_RAM_ADDR);

			//configure HS-PH
			//set acq_mode first
			SET_ACQ_MODE(AXI_HS_PH_RAM_ADDR, ACQ_MODE_PH);
			ethpacketheader_hsph.dst_ip[0] = ((u8_t*)(&(ph_ip_ptr)->addr))[0];
			ethpacketheader_hsph.dst_ip[1] = ((u8_t*)(&(ph_ip_ptr)->addr))[1];
			ethpacketheader_hsph.dst_ip[2] = ((u8_t*)(&(ph_ip_ptr)->addr))[2];
			ethpacketheader_hsph.dst_ip[3] = ((u8_t*)(&(ph_ip_ptr)->addr))[3];
			memcpy(ethpacketheader_hsph.dst_mac, ph_mac_ptr->addr, 6);
			ethpacketheader_hsph.acqmode = ACQ_MODE_PH;
			ethpacketheader_hsph.total_len = 556;
			ethpacketheader_hsph.length = 536;
			//udp checksum part should be changed
			tmp = Panoseti_EthPacketHeader_Init(AXI_HS_PH_RAM_ADDR, &ethpacketheader_hsph, PH_PACKET_VER);
			IMFIFO_MB_CTRL(AXI_HS_PH_RAM_ADDR);
			xil_printf("High Speed PH MODE: %d\r\n", tmp);
			Panoseti_IMFIFO_Reset(AXI_HS_PH_RAM_ADDR);
			IMFIFO_FPGA_CTRL_16BIT(AXI_HS_PH_RAM_ADDR);
		}
	//Wait for reset to complete
	for (delay = 0; delay < 1000; delay++);
	//Set acq_mode
	Xil_Out32(MAROC_DC + 32, regval);
	//Pulse the sw_trig if acquisition is disabled
	if (acq_mode == 0)
	{
		regval = Xil_In32(MAROC_DC + 32);
		regval |=0x8000;
		Xil_Out32(MAROC_DC + 32, regval);
		regval &= ~0x8000;
		Xil_Out32(MAROC_DC + 32, regval);
	}
}

//Reset the system
void ResetSys(u16 reset_mask)
{
	volatile u32 delay;
	//Pulse the MAROC_SC reset- first read reg2
	u32 regval = Xil_In32(MAROC_SC + 8);
	//Assert the maroc_SC_RST line
	Xil_Out32(MAROC_SC + 8, regval | 0x02);
	//Wait a bit- don't know maroc min pw
	for (delay = 0; delay < 100; delay++);
	//De-assert the maroc_SC line and assert the maroc_slow_control module reset
	Xil_Out32(MAROC_SC + 8, (regval & 0xfffffffd) | 0x01);
	//Restore previous value
	Xil_Out32(MAROC_SC + 8, regval);
	//Pulse the MAROC_DC reset- first read reg9
	regval = Xil_In32(MAROC_DC + 36);
	//Assert the maroc_DC module reset
	Xil_Out32(MAROC_DC + 36, regval | 0x80000000);
	//Restore previous value
	Xil_Out32(MAROC_DC + 36, regval);
}

//Set channel Mask- a 1 in any bit position masks that channel
void SetChannelMask(u8* data_ptr)
{
	int i;
	u32 val;
	for (i = 0; i<8;i++)
		{
			memcpy(&val, data_ptr,4);
			Xil_Out32(MAROC_DC + (i<<2),val);
			data_ptr+=4;
		}
	u32 regval = Xil_In32(MAROC_DC + 32);
	memcpy(&val, data_ptr,4);
	//Xil_Out32(MAROC_DC + 32, (regval & 0xfffffe00) | ((*data_ptr) & 0x1ff));
	Xil_Out32(MAROC_DC + 32, (regval & 0xfffffe00) | ((val) & 0x1ff));
}

//Set GOE Mask- a 1 in any bit position masks that channel
void SetGOEMask(u8* data_ptr)
{
	u32 val;
	u32 regval = Xil_In32(MAROC_DC + 44);
	memcpy(&val, data_ptr,4);
	Xil_Out32(MAROC_DC + 44, (regval & 0xfffffffc) | ((val) & 0x3));
}
//Read the HK ADC, and values from temp sensor, etc.  Put results in u16 array
int GetHouseKeeping(void)
{
	//Check the status of the SPI interface, return if it's in the process of transmitting
	if ((XSpi_ReadReg(&Spi, XSP_SR_OFFSET) & XSP_SR_TX_EMPTY_MASK) != 0) return -1;
	//Get the data from the Housekeeping ADC, LTC2496
	XSpi_Abort(&Spi);
	(void) XSpi_GetStatusReg(&Spi);
	//Data stable on rising edge for LTC2496
	XSpi_SetOptions(&Spi, XSP_MASTER_OPTION | XSP_MANUAL_SSELECT_OPTION);

	SPI_chan_mask = HKADC_SPI_MASK;
	//Need to rotate addr right, and put LSbit in MSbit due to funny mapping of ADC
	u8 adc_addr = ((hkadc_channel & 0x01)<<3) | (hkadc_channel>>1);
	//Data to write to the device
	SPI_TxBuf[0] = 0xb0 | adc_addr;
	SPI_TxBuf[1] = 0;
	SPI_TxBuf[2] = 0;
	SPI_bytes_to_send = 3;
	//This will be cleared in the interrupt routine
	SPI_flag = 1;
	//This arms the interrupt logic
	wr_int_arm = 1;
	//wr
	spi_sel = 0;
	UpdateGPIO();
	//wait for it to be cleared
	while (SPI_flag);
	//Check for out of range:
	if ((SPI_RxBuf[0] & 0x30) == 0x30) return 0xffff;
	if ((SPI_RxBuf[0] & 0x20) == 0) return 0;
	//Return a 16-bit result
	return ((SPI_RxBuf[0] & 0xf)<<12) + (SPI_RxBuf[1]<<4) + (SPI_RxBuf[2]>>4);
}

//Write the output channel of axi_gpio_mech: the persistent state bits, plus the transient bits
//of this write (FWID ROM address [29:24], stepper windings [3:0]). Every write must go through
//here, so that a write for one function does not clear the bits of the others.
void UpdateGPIO_mech(u32 transient)
{
	XGpio_DiscreteWrite(&Gpio_mech, GPIO_OUT_CHAN, ((u32)pps_cleaner_hold << 30) |
		(focus_limits_on << 23) | ((u32)shutter_override << 22) | (shutter_command << 21) | (fan_speed << 17) | transient);
}

//Update the GPIO that controls the stim, hv_enable, etc
void UpdateGPIO(void)
{
	XGpio_DiscreteWrite(&Gpio, GPIO_OUT_CHAN, ((ext_pps_io << 31)|(pps_sw << 30)|(led_flasher_sel << 29)|(ET_clk_reset<<28) | (flash_width<<24) | (flash_level<<19) | (flash_rate<<16) |
			(wr_int_arm<<15)|(spi_sel<<14)|(stim_rate<<10) | (stim_level<<2) | (stim_on<<1) | hv_rstb ));
}

void GetTMP125(void)
{
	//Data stable on rising edge for LTC2496
	XSpi_SetOptions(&Spi, XSP_MASTER_OPTION | XSP_MANUAL_SSELECT_OPTION);

	SPI_chan_mask = TMP125_SPI_MASK;
	//Data to write to the device
	SPI_TxBuf[0] = 0;
	SPI_TxBuf[1] = 0;
	SPI_bytes_to_send = 2;
	//This will be cleared in the interrupt routine
	SPI_flag = 1;
	//This arms the interrupt logic
	wr_int_arm = 1;
	spi_sel = 0;
	UpdateGPIO();
	//wait for it to be cleared
	while (SPI_flag);
	tmp125_val = (SPI_RxBuf[1]>>5) + (SPI_RxBuf[0]<<3);
}

// not only shutter status here, but also pll_locked and 1pps detect
void Get_shutter_status(void)
{
	//bit5 is shutter_status;
	//bit6 is light_sensor_status;
	//bit8 is pll_locked;(10MHz detected)
	//bit9 is 1PPS_detected;
	shutter_light_sensor_status =((XGpio_DiscreteRead(&Gpio_mech, GPIO_IN_CHAN))>>5) & (0x01b);
}
//Send the housekeeping data
void SendHouseKeeping(void)
{
#ifdef GOLD_COPY
	return;
#endif
//Allocate a pbuf
//struct pbuf *hk_pbuf;
hk_pbuf = pbuf_alloc(PBUF_TRANSPORT, 64, PBUF_RAM);
if (!hk_pbuf) {
	xil_printf("error allocating pbuf to send\r\n");
	return;
}
else
{
	//A pointer to the pbuf's payload
	char * hk_payload_ptr = hk_pbuf->payload;
	//Put the proper response code in the first two bytes
	*hk_payload_ptr++ = 0x20;
	*hk_payload_ptr++ = first_hk_pkt;
	first_hk_pkt = 0;
	*hk_payload_ptr++ = board_location & 0xff;
	*hk_payload_ptr++ = board_location>>8;
	//Copy the data from the ADC array
	memcpy(hk_payload_ptr, (char*)hkadc_array, 32);
	memcpy(hk_payload_ptr+32, &tmp125_val, 2);
	u16 value = XSysMon_GetAdcData(&SysMonInst, XSM_CH_TEMP);
	memcpy(hk_payload_ptr+34, &value,2);
	value = XSysMon_GetAdcData(&SysMonInst, XSM_CH_VCCINT);
	memcpy(hk_payload_ptr+36, &value,2);
	value = XSysMon_GetAdcData(&SysMonInst, XSM_CH_VCCAUX);
	memcpy(hk_payload_ptr+38, &value,2);
	memcpy(hk_payload_ptr+52, (char*) &FWID_0,4);
	memcpy(hk_payload_ptr+56, (char*) &FWID_1,4);
	//copy shutter_status and light_sensor_status here, 52[0] and 52[1]
	memcpy(hk_payload_ptr+48, &shutter_light_sensor_status,1);
	//Put PCBrev in byte 53
	memcpy(hk_payload_ptr+49, &PCBrev,1);
}
err_t err = udp_send(hk_pcb, hk_pbuf);
if (err != ERR_OK) {
	xil_printf("Error on command udp_send: %d\r\n", err);
	pbuf_free(hk_pbuf);
	return;
}
pbuf_free(hk_pbuf);
return;
}

//Set one of the DACs that control the White Rabbit VCOs
//which_dac = 0 for DAC1 (the main WR TCVCXO), 1 for DAC2 (the other one)
void Set_WRDAC(u8 which_dac, u16 value)
{
	XSpi_Abort(&Spi);
	//Data stable on falling edge for AD5662
	XSpi_SetOptions(&Spi, XSP_MASTER_OPTION | XSP_MANUAL_SSELECT_OPTION | XSP_CLK_ACTIVE_LOW_OPTION);
	u8 SendBuf[3];
	volatile u32 delay;
	SendBuf[0] = 0;
	SendBuf[1] = (u8)(value>>8);
	SendBuf[2] = (u8)(value & 0xff);
	XSpi_SetSlaveSelect(&Spi, which_dac ? VCO2_DAC_SPI_MASK: VCO1_DAC_SPI_MASK);
	XSpi_Transfer(&Spi, SendBuf, NULL, 3);
	XSpi_SetSlaveSelect(&Spi, 0xff);
		//TODO- figure out how to check when Spi is ready rather than just waiting
	for (delay = 0; delay < 300; delay++);

}

void SetupLTC2170(void)
{
	//Need to send the following values to the chip after power up
	//We'll recast these as u8s, so put the data in the MSB, the address in the LSB
	//The u8 cast will send the address out first, as it should be
	u16 regvals [5] = {0x8000, 	//software reset
				   0x001,			//power up
				   0x602,			//1-lane, 12-bit
				   0x003,			//testpattern off
				   0x004};		//testpattern off
	XSpi_Abort(&Spi);
	//Data stable on rising edge LTC2170
	XSpi_SetOptions(&Spi, XSP_MASTER_OPTION | XSP_MANUAL_SSELECT_OPTION);

	int i;
	for (i=0; i<5; i++)
	{
		SPI_chan_mask = DAQADC_SPI_MASK;
		//Data to write to the device
		SPI_TxBuf[0] = regvals[i] & 0xff;
		SPI_TxBuf[1] = regvals[i] >>8;
		SPI_bytes_to_send = 2;
		//This will be cleared in the interrupt routine
		SPI_flag = 1;
		//This arms the interrupt logic
		wr_int_arm = 1;
		spi_sel = 0;
		UpdateGPIO();
		//wait for it to be cleared
		while (SPI_flag);
		/*
		XSpi_SetSlaveSelect(&Spi, DAQADC_SPI_MASK);
		XSpi_Transfer(&Spi, (u8*)(regvals+i), NULL, 2);
		XSpi_SetSlaveSelect(&Spi, 0xff);
		*/
	}
}

//Initialize the ph_baseline array
int PH_BL_Init(u16 * ph_baseline_array)
{
	volatile int delay;
	//u16 ReceiveLength;
	u16 i;
	//u32 RxWord0;
	//u32 RxWord1;
	//We need to turn off the stim generator. Store old value so we can restore
	//Also turn off the HV by asserting hv_rstb
	u8 old_stim_on = stim_on;
	hv_rstb=0;
	stim_on = 0;
	UpdateGPIO();
	//Wait for HV to decay
	waitabit(6);
	//We want to set the acq_mode temporarily to PH, then pulse the sw_trig bit
	//It would be good to mask all triggers before doing this (other than sw_trig)- should put a "mask_all" bit in hardware
	//Get the value of slv_reg8 & 9- we need to preserve the mask bits
	u32 reg8val = Xil_In32(MAROC_DC + 32);
	u32 reg9val = Xil_In32(MAROC_DC + 36);
	//Initialize the bl_array to zero; we'll add up a bunch and get an average
	for (i=0;i<256;i++) ph_baseline_array[i] = 0;

	//Iterate 9 times and throw away the first one (because it was
	//  hanging around in the CC FIFO) to get an average of 8
	u8 loopcount;
	u16 ph_cache[256];
	//for (loopcount = 0; loopcount < 9; loopcount++)
	for (loopcount = 0; loopcount < 8; loopcount++)
	{
		Xil_Out32(MAROC_DC + 32, (reg8val & 0xfffff9ff) | 0x200); //set acq_mode to 01
		//Set stop channel to max
		Xil_Out32(MAROC_DC + 36, (reg9val & 0x80ffffff) | (MAX_STOP_CHANNEL<<24));
		//Clear the PH_Fifo and wait for it to be empty
		//XLlFifo_RxReset(&PH_Fifo);
		//while (!XLlFifo_IsRxEmpty(&PH_Fifo))XLlFifo_RxReset(&PH_Fifo);
		//Pulse the sw_trig
		Xil_Out32(MAROC_DC + 32, (reg8val & 0xfffff9ff) | 0x8200);
		Xil_Out32(MAROC_DC + 32, (reg8val & 0xffff79ff) | 0x200);
		//Wait for FIFO to fill
		for (delay = 0; delay < 10000; delay++);
		//We'll average 8 baselines
		//GetLen returns num bytes; convert to num u32s
		/***************It's implemented in FPGA********************************/
		/*
		ReceiveLength = (XLlFifo_iRxGetLen(&PH_Fifo))/4;
		if (ReceiveLength == 0)
			{
				xil_printf("no data returned in BL routine");
				return -1;
			}
		u32 expected_length =(MAX_STOP_CHANNEL<<2) + 1;
		if ((ReceiveLength>0) && (ReceiveLength != expected_length))
			{
				//Wrong packet length, need to read them out and dump them
				xil_printf("Received %d words in BL routine, SB %d\n", ReceiveLength, expected_length);
				for (i=0; i< ReceiveLength; i++)
					RxWord0 = XLlFifo_RxGetWord(&PH_Fifo);
				return -1;
			}
		u16 bl_array_index=0;
		for (i=0; i < (ReceiveLength/2); i++)
			{
				RxWord1 = XLlFifo_RxGetWord(&PH_Fifo) & 0x0fff0fff;
				RxWord0 = XLlFifo_RxGetWord(&PH_Fifo) & 0x0fff0fff;
		#define RESIDUAL_BL 10
				if ((i>=ADC_LATENCY_SKIP_VAL) && (loopcount > 0))
				if ((i - ADC_LATENCY_SKIP_VAL) & 0x01)
				{
					ph_baseline_array[bl_array_index++] += (RxWord0 & 0xfff) - RESIDUAL_BL;
					ph_baseline_array[bl_array_index++] += (RxWord0>>16)  - RESIDUAL_BL;
					ph_baseline_array[bl_array_index++] += (RxWord1 & 0xfff) - RESIDUAL_BL;
					ph_baseline_array[bl_array_index++] += (RxWord1>>16)  - RESIDUAL_BL;
				}
				if (bl_array_index>255)break;
			}
		RxWord1 = XLlFifo_RxGetWord(&PH_Fifo);
		*/
		/**********************************************************************/
		u16 bl_array_index=0;
		Cache_Read(0,ph_cache);
		for(bl_array_index=0;bl_array_index<256;bl_array_index++)
		{
		#define RESIDUAL_BL 10
			ph_baseline_array[bl_array_index] += (ph_cache[bl_array_index] & 0xfff) - RESIDUAL_BL;
		}
	}
	for (i = 0; i<256; i++)
	{
		ph_baseline_array[i] = ph_baseline_array[i]>>3;
		//xil_printf("i=%d, d=%x\r\n",i,ph_baseline_array[i]);
	}
	/*****For test*************************/
	/*
	u16 test_data[256];
	for(i=0;i<256;i++)test_data[i] = i;
	BL_Write(test_data);
	*/
	/**************************************/
	BL_Write(ph_baseline_array);
	u16 bl_data_r[256];
	BL_Read(bl_data_r);
	char bl_state;
	bl_state = BL_Check(ph_baseline_array, bl_data_r);
	//bl_state = BL_Check(test_data, bl_data_r);
	if(bl_state < 0)
	{
		xil_printf("BL data check result: Incorrect!\n\r");
		return bl_state;
	}
	else
		xil_printf("BL data check result: Correct!\n\r");
#ifdef VERBOSE
	for (i = 0; i<64; i++)
	{
		for (delay = 0; delay < 4; delay++)
			xil_printf("%d ",ph_baseline_array[4*i+delay]);
		xil_printf("\n");
	}
#endif
	//Restore previous values
	Xil_Out32(MAROC_DC + 32, (reg8val));
	Xil_Out32(MAROC_DC + 36, (reg9val));
	stim_on = old_stim_on;
	//hv_rstb = 1;
	//UpdateGPIO();
	Set_HV(HV_settings);

	//Clear the PH_Fifo and wait for it to be empty
	//XLlFifo_RxReset(&PH_Fifo);
	//while (!XLlFifo_IsRxEmpty(&PH_Fifo))XLlFifo_RxReset(&PH_Fifo);


	//Now send back the bl_array data
	hk_pbuf = pbuf_alloc(PBUF_TRANSPORT, 516, PBUF_RAM);
	if (!hk_pbuf) {
		xil_printf("error allocating pbuf to send\r\n");
		return -1;
	}
	{

		//Copy the command payload
		char * hk_payload_ptr = hk_pbuf->payload;
		*hk_payload_ptr = 0x07;
		memcpy(hk_payload_ptr+4, (char*)ph_baseline_array, 512);
	}
	//err_t err = udp_send(cmd_pcb, hk_pbuf);
	err_t err = udp_sendto(cmd_pcb, hk_pbuf, &host_ipaddr, host_cmdport);
	if (err != ERR_OK) {
		xil_printf("Error on command udp_send: %d\r\n", err);
		pbuf_free(hk_pbuf);
		return -1;
	}
	pbuf_free(hk_pbuf);



	return 0;
}

int Read_SW_PH()
{
	volatile int delay;
	u16 ph_baseline_array[256];
	//u16 ReceiveLength;
	u16 i;
	//We need to turn off the stim generator. Store old value so we can restore
	//Also turn off the HV by asserting hv_rstb
	u8 old_stim_on = stim_on;
	hv_rstb=0;
	stim_on = 0;
	UpdateGPIO();
	//Wait for HV to decay
	waitabit(6);
	//We want to set the acq_mode temporarily to PH, then pulse the sw_trig bit
	//It would be good to mask all triggers before doing this (other than sw_trig)- should put a "mask_all" bit in hardware
	//Get the value of slv_reg8 & 9- we need to preserve the mask bits
	u32 reg8val = Xil_In32(MAROC_DC + 32);
	u32 reg9val = Xil_In32(MAROC_DC + 36);
	//Initialize the bl_array to zero; we'll add up a bunch and get an average
	for (i=0;i<256;i++) ph_baseline_array[i] = 0;
	//Iterate 9 times and throw away the first one (because it was
	//  hanging around in the CC FIFO) to get an average of 8
	u8 loopcount;
	u16 ph_cache[256];

	Xil_Out32(MAROC_DC + 32, (reg8val & 0xfffff9ff) | 0x200); //set acq_mode to 01
	//Set stop channel to max
	Xil_Out32(MAROC_DC + 36, (reg9val & 0x80ffffff) | (MAX_STOP_CHANNEL<<24));
	//Pulse the sw_trig
	Xil_Out32(MAROC_DC + 32, (reg8val & 0xfffff9ff) | 0x8200);
	Xil_Out32(MAROC_DC + 32, (reg8val & 0xffff79ff) | 0x200);
	//Wait for FIFO to fill
	for (delay = 0; delay < 10000; delay++);

	u16 bl_array_index=0;
	Cache_Read(0,ph_cache);
	for(bl_array_index=0;bl_array_index<256;bl_array_index++)
	{
		#define RESIDUAL_BL 10
		ph_baseline_array[bl_array_index] = (ph_cache[bl_array_index] & 0xfff) - RESIDUAL_BL;
	}

	//Restore previous values
	Xil_Out32(MAROC_DC + 32, (reg8val));
	Xil_Out32(MAROC_DC + 36, (reg9val));
	stim_on = old_stim_on;
	//hv_rstb = 1;
	//UpdateGPIO();
	Set_HV(HV_settings);

	//Now send back the bl_array data
	hk_pbuf = pbuf_alloc(PBUF_TRANSPORT, 516, PBUF_RAM);
	if (!hk_pbuf) {
		xil_printf("error allocating pbuf to send\r\n");
		return -1;
	}
	else{
		//Copy the command payload
		char * hk_payload_ptr = hk_pbuf->payload;
		*hk_payload_ptr = 0x87;
		memcpy(hk_payload_ptr+4, (char*)ph_baseline_array, 512);
	}
	//err_t err = udp_send(cmd_pcb, hk_pbuf);
	err_t err = udp_sendto(cmd_pcb, hk_pbuf, &host_ipaddr, host_cmdport);
	if (err != ERR_OK) {
		xil_printf("Error on command udp_send: %d\r\n", err);
		pbuf_free(hk_pbuf);
		return -1;
	}
	pbuf_free(hk_pbuf);

	return 0;
}

int Write_BL(u16 *ph_baseline_array){
	xil_printf("ph_bl[0]=%d\r\n", ph_baseline_array[0]);
	xil_printf("ph_bl[1]=%d\r\n", ph_baseline_array[1]);
	BL_Write(ph_baseline_array);
	u16 bl_data_r[256];
	BL_Read(bl_data_r);
	char bl_state;
	bl_state = BL_Check(ph_baseline_array, bl_data_r);
	//bl_state = BL_Check(test_data, bl_data_r);
	if(bl_state < 0)
	{
		xil_printf("BL data check result: Incorrect!\n\r");
		return bl_state;
	}
	else
	{
		xil_printf("BL data check result: Correct!\n\r");
		return 0;
	}
}

#ifdef PH_REMAP
void InitRemap(u16* remap_array)
{
	//There is no doubt a more code-compact way to do this- this approach takes 4088B to set the 256 2B values required
	remap_array[0]=24;
	remap_array[1]=96;
	remap_array[2]=240;
	remap_array[3]=255;
	remap_array[4]=8;
	remap_array[5]=112;
	remap_array[6]=241;
	remap_array[7]=254;
	remap_array[8]=9;
	remap_array[9]=113;
	remap_array[10]=225;
	remap_array[11]=238;
	remap_array[12]=25;
	remap_array[13]=97;
	remap_array[14]=224;
	remap_array[15]=239;
	remap_array[16]=26;
	remap_array[17]=98;
	remap_array[18]=208;
	remap_array[19]=223;
	remap_array[20]=10;
	remap_array[21]=114;
	remap_array[22]=209;
	remap_array[23]=222;
	remap_array[24]=11;
	remap_array[25]=115;
	remap_array[26]=193;
	remap_array[27]=206;
	remap_array[28]=27;
	remap_array[29]=99;
	remap_array[30]=192;
	remap_array[31]=207;
	remap_array[32]=28;
	remap_array[33]=100;
	remap_array[34]=176;
	remap_array[35]=191;
	remap_array[36]=12;
	remap_array[37]=116;
	remap_array[38]=177;
	remap_array[39]=190;
	remap_array[40]=13;
	remap_array[41]=117;
	remap_array[42]=161;
	remap_array[43]=174;
	remap_array[44]=29;
	remap_array[45]=101;
	remap_array[46]=160;
	remap_array[47]=175;
	remap_array[48]=30;
	remap_array[49]=102;
	remap_array[50]=144;
	remap_array[51]=159;
	remap_array[52]=14;
	remap_array[53]=118;
	remap_array[54]=145;
	remap_array[55]=158;
	remap_array[56]=15;
	remap_array[57]=119;
	remap_array[58]=129;
	remap_array[59]=142;
	remap_array[60]=31;
	remap_array[61]=103;
	remap_array[62]=128;
	remap_array[63]=143;
	remap_array[64]=40;
	remap_array[65]=80;
	remap_array[66]=243;
	remap_array[67]=252;
	remap_array[68]=56;
	remap_array[69]=64;
	remap_array[70]=242;
	remap_array[71]=253;
	remap_array[72]=57;
	remap_array[73]=65;
	remap_array[74]=226;
	remap_array[75]=237;
	remap_array[76]=41;
	remap_array[77]=81;
	remap_array[78]=227;
	remap_array[79]=236;
	remap_array[80]=42;
	remap_array[81]=82;
	remap_array[82]=211;
	remap_array[83]=220;
	remap_array[84]=58;
	remap_array[85]=66;
	remap_array[86]=210;
	remap_array[87]=221;
	remap_array[88]=59;
	remap_array[89]=67;
	remap_array[90]=194;
	remap_array[91]=205;
	remap_array[92]=43;
	remap_array[93]=83;
	remap_array[94]=195;
	remap_array[95]=204;
	remap_array[96]=44;
	remap_array[97]=84;
	remap_array[98]=179;
	remap_array[99]=188;
	remap_array[100]=60;
	remap_array[101]=68;
	remap_array[102]=178;
	remap_array[103]=189;
	remap_array[104]=61;
	remap_array[105]=69;
	remap_array[106]=162;
	remap_array[107]=173;
	remap_array[108]=45;
	remap_array[109]=85;
	remap_array[110]=163;
	remap_array[111]=172;
	remap_array[112]=46;
	remap_array[113]=86;
	remap_array[114]=147;
	remap_array[115]=156;
	remap_array[116]=62;
	remap_array[117]=70;
	remap_array[118]=146;
	remap_array[119]=157;
	remap_array[120]=63;
	remap_array[121]=71;
	remap_array[122]=130;
	remap_array[123]=141;
	remap_array[124]=47;
	remap_array[125]=87;
	remap_array[126]=131;
	remap_array[127]=140;
	remap_array[128]=88;
	remap_array[129]=32;
	remap_array[130]=244;
	remap_array[131]=251;
	remap_array[132]=72;
	remap_array[133]=48;
	remap_array[134]=245;
	remap_array[135]=250;
	remap_array[136]=73;
	remap_array[137]=49;
	remap_array[138]=229;
	remap_array[139]=234;
	remap_array[140]=89;
	remap_array[141]=33;
	remap_array[142]=228;
	remap_array[143]=235;
	remap_array[144]=90;
	remap_array[145]=34;
	remap_array[146]=212;
	remap_array[147]=219;
	remap_array[148]=74;
	remap_array[149]=50;
	remap_array[150]=213;
	remap_array[151]=218;
	remap_array[152]=75;
	remap_array[153]=51;
	remap_array[154]=197;
	remap_array[155]=202;
	remap_array[156]=91;
	remap_array[157]=35;
	remap_array[158]=196;
	remap_array[159]=203;
	remap_array[160]=92;
	remap_array[161]=36;
	remap_array[162]=180;
	remap_array[163]=187;
	remap_array[164]=76;
	remap_array[165]=52;
	remap_array[166]=181;
	remap_array[167]=186;
	remap_array[168]=77;
	remap_array[169]=53;
	remap_array[170]=165;
	remap_array[171]=170;
	remap_array[172]=93;
	remap_array[173]=37;
	remap_array[174]=164;
	remap_array[175]=171;
	remap_array[176]=94;
	remap_array[177]=38;
	remap_array[178]=148;
	remap_array[179]=155;
	remap_array[180]=78;
	remap_array[181]=54;
	remap_array[182]=149;
	remap_array[183]=154;
	remap_array[184]=79;
	remap_array[185]=55;
	remap_array[186]=133;
	remap_array[187]=138;
	remap_array[188]=95;
	remap_array[189]=39;
	remap_array[190]=132;
	remap_array[191]=139;
	remap_array[192]=104;
	remap_array[193]=16;
	remap_array[194]=247;
	remap_array[195]=248;
	remap_array[196]=120;
	remap_array[197]=0;
	remap_array[198]=246;
	remap_array[199]=249;
	remap_array[200]=121;
	remap_array[201]=1;
	remap_array[202]=230;
	remap_array[203]=233;
	remap_array[204]=105;
	remap_array[205]=17;
	remap_array[206]=231;
	remap_array[207]=232;
	remap_array[208]=106;
	remap_array[209]=18;
	remap_array[210]=215;
	remap_array[211]=216;
	remap_array[212]=122;
	remap_array[213]=2;
	remap_array[214]=214;
	remap_array[215]=217;
	remap_array[216]=123;
	remap_array[217]=3;
	remap_array[218]=198;
	remap_array[219]=201;
	remap_array[220]=107;
	remap_array[221]=19;
	remap_array[222]=199;
	remap_array[223]=200;
	remap_array[224]=108;
	remap_array[225]=20;
	remap_array[226]=183;
	remap_array[227]=184;
	remap_array[228]=124;
	remap_array[229]=4;
	remap_array[230]=182;
	remap_array[231]=185;
	remap_array[232]=125;
	remap_array[233]=5;
	remap_array[234]=166;
	remap_array[235]=169;
	remap_array[236]=109;
	remap_array[237]=21;
	remap_array[238]=167;
	remap_array[239]=168;
	remap_array[240]=110;
	remap_array[241]=22;
	remap_array[242]=151;
	remap_array[243]=152;
	remap_array[244]=126;
	remap_array[245]=6;
	remap_array[246]=150;
	remap_array[247]=153;
	remap_array[248]=127;
	remap_array[249]=7;
	remap_array[250]=134;
	remap_array[251]=137;
	remap_array[252]=111;
	remap_array[253]=23;
	remap_array[254]=135;
	remap_array[255]=136;

}
#endif

void InitXADC(void)
{
	//Initialize the XADC
		XSysMon_Config *SysMonConfigPtr;
		SysMonConfigPtr = XSysMon_LookupConfig(SYSMON_DEVICE_ID);
		if (SysMonConfigPtr == NULL) {
			return;
		}
		XSysMon_CfgInitialize(&SysMonInst, SysMonConfigPtr,
		SysMonConfigPtr->BaseAddress);
		XSysMon_SetSequencerMode(&SysMonInst, XSM_SEQ_MODE_SAFE);
		XSysMon_SetSeqChEnables(&SysMonInst, XSM_SEQ_CH_TEMP |
							XSM_SEQ_CH_VCCAUX |
							XSM_SEQ_CH_VCCINT);
		XSysMon_SetAdcClkDivisor(&SysMonInst, 32);
		XSysMon_SetSequencerMode(&SysMonInst, XSM_SEQ_MODE_CONTINPASS);
}


void waitabit(u8 val)
{
	u8 time_now;
	u8 i;
	for (i=0;i<val;i++)
	{
		time_now = interrupt_counter & 0xff;
		while(time_now == (interrupt_counter & 0xff));
	}
	return;
}

void WR_int_callback()
{
	//Set the SPI MUX to grab control
	spi_sel = 1;
	UpdateGPIO();
	//volatile u32 delay;
	XSpi_SetSlaveSelect(&Spi, SPI_chan_mask);
	Status = XSpi_Transfer(&Spi, SPI_TxBuf, SPI_RxBuf, SPI_bytes_to_send);
	while ((XSpi_ReadReg(&Spi, XSP_SR_OFFSET) & XSP_SR_TX_EMPTY_MASK) != 0);
	//for (delay = 0; delay < 30000; delay++);
	XSpi_SetSlaveSelect(&Spi, 0xff);
	spi_sel = 0;
	wr_int_arm = 0;
	UpdateGPIO();
	SPI_flag = 0;
}
void get_FWID(void)
{
	s8 addr;
	for (addr = 31; addr >= 0; addr--)
	{
		//XGpio_DiscreteWrite(&Gpio_mech, GPIO_OUT_CHAN, (addr<<24) | (focus_limits_on <<23) | (shutter_power<<22) | (shutter_open<<21) | (fan_speed<<17));
		UpdateGPIO_mech(addr<<24);
		FWID_0 = (FWID_0<<1) | ((XGpio_DiscreteRead(&Gpio_mech, GPIO_IN_CHAN) & 0x10) == 0x10);
	}
	for (addr = 63; addr >= 32; addr--)
	{
		//XGpio_DiscreteWrite(&Gpio_mech, GPIO_OUT_CHAN, (addr<<24) | (focus_limits_on <<23) | (shutter_power<<22) | (shutter_open<<21) | (fan_speed<<17));
		UpdateGPIO_mech(addr<<24);
		FWID_1 = (FWID_1<<1) | ((XGpio_DiscreteRead(&Gpio_mech, GPIO_IN_CHAN) & 0x10) == 0x10);
	}
	//If the PCBrev_n pin is pulled down, it's a rev1 board
	PCBrev = (XGpio_DiscreteRead(&Gpio_mech, GPIO_IN_CHAN) & 0x80) == 0;
}

//Move the focus stage to 'target' above the zero point, 0<= steps <= MAXSTEPS
//Steps = 0 tells the routine to recalibrate
//statptr points to int array giving several status values:
// initial (stored) position
// #steps actually moved
// final position
// status (whether a cal was done, whether a hard limit was hit)
//Return value is 0 if all is well, -1 if problem
#define MAXSTEPS 50000
//ENDZONESIZE should be guaranteed to get from the mechanical stop to the "limit-switch-illuminated" zone
//#define ENDZONESIZE 300
//BACKOFF should be guaranteed to get solidly into or out of the "limit-switch-dark" zone after the switch has changed state
//#define BACKOFF 200
//#define STEPONTIME 10000
//#define STEPOFFTIME 10000
int set_focus(u16 target, int* statptr)
{
	if ((target > MAXSTEPS) || (target < 0)) return -1;
	//Turn on the limit switch LED
	focus_limits_on = 1;
	//XGpio_DiscreteWrite(&Gpio_mech, GPIO_OUT_CHAN, (focus_limits_on <<23) | (shutter_power<<22) | (shutter_open<<21) | (fan_speed<<17));
	UpdateGPIO_mech(0);
	//Read from flash where the stage was left. If no stored value, return is -1
	int position = get_stored_focus();
	xil_printf("position = %d\n", position);
	u8 last_phase = 0;
	if (position != -1) last_phase = position & 0x3;
	//We'll return that value in the statptr array, and report it back to the host
	*statptr = position;
	//moved will hold the number of steps that the move_stepper fcn has commanded
	// (not the number passed to it, if it hits an electrical limit)
	int moved;
	//move_sum will hold the total number of steps commanded
	int move_sum = 0;
	//move_stat will hold other status flags
	int move_stat = 0;
	if ((position < 0) || (target == 0) || (position > MAXSTEPS))
	//either we're commanded to recal (target = 0) or we don't have a stored position
	//  (position < 0), or we don't have a stored position that makes sense,
	//so we need to recal
	{
		//Set the LSB of move_stat to indicate that a recal was attempted
		move_stat |= 1;
		if (!focus_limit_dark())
		{
			//We're in the middle range.  Step down until we hit limit
			move_sum += move_stepper(0 - MAXSTEPS, last_phase, 0);
			//Go a little farther to make sure the limit stays hit
			move_sum += move_stepper(0 - BACKOFF, last_phase, 1);
		}
		else
		{
			//Now we should be dark.  Move up to see if we get out
			move_sum += move_stepper(ENDZONESIZE, last_phase, 1);
			if (focus_limit_dark())
			{
				//Still dark, so must have been in the upper endzone and hit the upper mech stop,
				//Set bit 1 of move_stat to indicate this
				move_stat |= 2;
				//Move down out of the endzone, with limits overridden
				move_sum += move_stepper(0 - ENDZONESIZE, last_phase, 1);
				//Go a little farther to make sure the limit stays hit
				move_sum += move_stepper(0 - MAXSTEPS, last_phase, 0);
				//Go a little farther to make sure the limit stays hit
				move_sum += move_stepper(0 - BACKOFF, last_phase, 1);
			}
			else
			{
				//We got out of the dark zone by moving up, so we were in the lower one.
				//Set bit 2 of move_stat to indicate this
				move_stat |= 4;
				//Move down into the endzone, with limits on
				move_sum += move_stepper(0 - ENDZONESIZE, last_phase, 0);
				//Go a little farther to make sure the limit stays hit
				move_sum += move_stepper(0 - BACKOFF, last_phase, 1);
			}
		}
		//Now we should be BACKOFF below the lower optical limit; move out of it
		move_sum += move_stepper(ENDZONESIZE, last_phase, 1);
		//We've completed calibration to 0, so call this position 0
		position = 0;

	}
	//We've recalibrated to 0 or didn't need to.  If target = 0, we'll fall through and return
	//Else we had to recal bc we had no stored focus, so move to the desired point
	if (target > 0)
	{
		//We have the stored position, or we've recal'ed to 0
		//move_stepper returns the number of steps actually moved
		//  which will be less than that commanded, if a limit is hit
		moved = move_stepper((target - position), last_phase, 0);
		position = position + moved;
		move_sum += moved;
		//Need to check if hit the (upper) limit and back off a bit if so
		if (focus_limit_dark())
		{
			moved = move_stepper((0 - BACKOFF), last_phase, 1);
			position = position + moved;
			move_sum += moved;
		}
	}
	//In all cases, store the new position
	store_focus(position);
	*(statptr + 1) = move_sum;
	*(statptr + 2) = position;
	*(statptr + 3) = move_stat;
	focus_limits_on = 0;
	//XGpio_DiscreteWrite(&Gpio_mech, GPIO_OUT_CHAN, (focus_limits_on <<23) | (shutter_power<<22) | (shutter_open<<21) | (fan_speed<<17));
	UpdateGPIO_mech(0);
	return 0;
}
//Move the stepper a number of steps,
//  stop when limit is hit if limit_override = 0
//We pass last_phase to the fcn so it can start with the right pulse phase
int move_stepper(int steps, u8 last_phase, u8 limit_override)
{
	volatile int delay;
	int moved = 0;
	u8 direc = (steps>=0);
	int stepnum = last_phase;
	if (direc == 1)
	{
		while(stepnum < (steps + last_phase))
		{
			if (!limit_override && focus_limit_dark()) break;
			stepnum++;
			moved++;
			ChangeStepper(stepnum & 0x3);
			for (delay = 0; delay< STEPONTIME; delay++);
			ChangeStepper(4);
			for (delay = 0; delay< STEPOFFTIME; delay++);
		}
	}
	else
	{
		while(stepnum > (steps + last_phase))
		{
			if (!limit_override && focus_limit_dark()) break;
			stepnum--;
			moved--;
			ChangeStepper(stepnum & 0x3);
			for (delay = 0; delay< STEPONTIME; delay++);
			ChangeStepper(4);
			for (delay = 0; delay< STEPOFFTIME; delay++);
		}
	}
	return moved;
}
void ChangeStepper(u8 phase)
{
	//Two windings are energized for each phase
	//If phase is not 0, 1, 2, or 3, turn off all windings
	u8 mask = 0;
	if (phase == 0) mask = 0x3;
	else if (phase == 1) mask = 0x6;
	else if (phase == 2) mask = 0xc;
	else if (phase == 3) mask = 0x9;
	//XGpio_DiscreteWrite(&Gpio_mech, GPIO_OUT_CHAN, (focus_limits_on <<23) | (shutter_power<<22) | (shutter_open<<21) | (fan_speed<<17) | mask);
	UpdateGPIO_mech(mask);
}
int get_stored_focus(void)
{
	gpio_sel_mb();
	u8 read_array[4];
	flash_read(FLASH_MBREGION_BASE, read_array, 4);
	gpio_sel_wr();
	return (int)(*(int*)read_array);
}
void store_focus(int position)
{
	gpio_sel_mb();
	flash_erase_sector(FLASH_MBREGION_BASE);
	u8 write_array[256] = {0};
	*((int*)write_array) = position;
	flash_write_page(0xf10000, write_array, 256);
	gpio_sel_wr();
	return;
}
//Returns a 1 if the limit is dark, 0 if it's light
//Must turn on limit before using, else it always returns 1
u8 focus_limit_dark(void)
{
	// with the new optical stop design, we inverted the output here.
	if((XGpio_DiscreteRead(&Gpio_mech, GPIO_IN_CHAN) & 0x2) == 2)
		return 0; // return 1;
	else
		return 1; // return 0;
}

//Send the results of the focus motor operation
void SendStepperData(int * statptr)
{
	//Allocate a pbuf
	hk_pbuf = pbuf_alloc(PBUF_TRANSPORT, 64, PBUF_RAM);
	if (!hk_pbuf) {
		//xil_printf("error allocating pbuf to send\r\n");
		return;
	}
	else
	{
		//A pointer to the pbuf's payload
		char * hk_payload_ptr = hk_pbuf->payload;
		//Put the proper response code in the first two bytes
		*hk_payload_ptr++ = 0x05;
		//Advance to next int alignment
		hk_payload_ptr+=3;
		int* intptr = (int*)hk_payload_ptr;
		*intptr++ = *statptr++;
		*intptr++ = *statptr++;
		*intptr++ = *statptr++;
		*intptr++ = *statptr++;
	}
	err_t err = udp_send(hk_pcb, hk_pbuf);
	if (err != ERR_OK) {
		//xil_printf("Error on command udp_send: %d\r\n", err);
		pbuf_free(hk_pbuf);
		return;
	}
	pbuf_free(hk_pbuf);
	return;
}

//Get the mac address of the specified IP address
int GetMacAddress(struct netif *netif, ip4_addr_t *dst_ip_ptr, struct eth_addr **dst_mac_ptr)
{
	u16 port = 59999;
	ip4_addr_t ip_ret;
	ip4_addr_t *ip_ret_ptr = &ip_ret;
	u8 mac_timeout = 20;
	char tmp = -1;
	int state = UdpSendData(dst_ip_ptr, port,"looking for mac address");
	if(state < 0)
	{
		xil_printf("UdpSendData failed: %d\r\n", state);
		return state;
	}
	while(mac_timeout > 0)
	{
			xemacif_input(netif);
			if (TcpFastTmrFlag)
			{
				TcpFastTmrFlag = 0;
				tmp = etharp_find_addr(netif, dst_ip_ptr, dst_mac_ptr, &ip_ret_ptr);
				if(tmp >= 0) break;
				int state = UdpSendData(dst_ip_ptr, port,"looking for mac address");
				if(state < 0)
				{
					xil_printf("UdpSendData failed: %d\r\n", state);
					return state;
				}
				mac_timeout--;
				xil_printf("looking for mac address...%d\r\n",20-mac_timeout);
			}
	}
	if(mac_timeout == 0)
		return -4;
	else
		return 0;
}

int UdpSendData(ip4_addr_t *dst_ip_ptr, u16 port, char *d)
{
	struct pbuf *arp_pbuf;
	int len = strlen(d);
	arp_pbuf = pbuf_alloc(PBUF_TRANSPORT, len, PBUF_RAM);
	if (!arp_pbuf) {
		xil_printf("error allocating pbuf to send\r\n");
		return -1;
	}
	char * arp_payload_ptr = arp_pbuf->payload;
	memcpy(arp_payload_ptr, d, len);
	struct udp_pcb *arp_pcb;
	/* create a udp socket for the arp data */
	arp_pcb = udp_new();
	if (!arp_pcb) {
		xil_printf("Error creating PCB. Out of Memory\r\n");
		return -2;
	}
	/* connect to the dst IP**************************/
	err_t err;
	err = udp_connect(arp_pcb, dst_ip_ptr, port);
	if (err != ERR_OK)
		xil_printf("error on udp_connect: %x\n\r", err);
	err = udp_send(arp_pcb, arp_pbuf);
	if (err != ERR_OK) {
		xil_printf("Error on command udp_send: %d\r\n", err);
		pbuf_free(arp_pbuf);
		udp_remove(arp_pcb);
		return -3;
	}
	pbuf_free(arp_pbuf);
	udp_remove(arp_pcb);
	return 0;
}

void print_packet_info(EthPacketHeader_Keys ethpacketheader_key)
{
	xil_printf("-src_ip = %d.%d.%d.%d\r\n", 		ethpacketheader_key.src_ip[0],
													ethpacketheader_key.src_ip[1],
													ethpacketheader_key.src_ip[2],
													ethpacketheader_key.src_ip[3]);
	xil_printf("-dst_ip = %d.%d.%d.%d\r\n", 		ethpacketheader_key.dst_ip[0],
													ethpacketheader_key.dst_ip[1],
													ethpacketheader_key.dst_ip[2],
													ethpacketheader_key.dst_ip[3]);
	xil_printf("-src_mac = %x %x %x %x %x %x \r\n",	ethpacketheader_key.src_mac[0],
											  	  	ethpacketheader_key.src_mac[1],
													ethpacketheader_key.src_mac[2],
													ethpacketheader_key.src_mac[3],
													ethpacketheader_key.src_mac[4],
													ethpacketheader_key.src_mac[5]);
	xil_printf("-dst_mac = %x %x %x %x %x %x \r\n",	ethpacketheader_key.dst_mac[0],
													ethpacketheader_key.dst_mac[1],
													ethpacketheader_key.dst_mac[2],
													ethpacketheader_key.dst_mac[3],
													ethpacketheader_key.dst_mac[4],
													ethpacketheader_key.dst_mac[5]);
}

void Software_PPS(void)
{
	pps_sw = 1;
	UpdateGPIO();
	for (int delay = 0; delay < 1000; delay++);
	pps_sw = 0;
	UpdateGPIO();
}
