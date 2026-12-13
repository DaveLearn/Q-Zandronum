// Browser build: the auth-server login (SRP over OpenSSL) is compiled out.
// These stand-ins keep the rest of the network code linking; logging in to
// an account simply never succeeds. Single-player doesn't use any of this.

#include "network.h"
#include "network/sv_auth.h"
#include "network/srp.h"

void NETWORK_AUTH_Construct( void ) {}
void NETWORK_AUTH_Destruct( void ) {}
NETADDRESS_s NETWORK_AUTH_GetServerAddress( void ) { return NETADDRESS_s(); }
NETADDRESS_s NETWORK_AUTH_GetCachedServerAddress( void ) { return NETADDRESS_s(); }
void SERVER_AUTH_ParsePacket( BYTESTREAM_s *pByteStream ) {}
void SERVER_InitClientSRPData ( const ULONG ulClient ) {}
bool SERVER_ProcessSRPClientCommand( LONG lCommand, BYTESTREAM_s *pByteStream ) { return false; }

struct SRPUser * CALL_CONV srp_user_new( SRP_HashAlgorithm, SRP_NGType, const char *,
	const unsigned char *, int, const char *, const char *, int ) { return NULL; }
void CALL_CONV srp_user_delete( struct SRPUser * ) {}
int CALL_CONV srp_user_is_authenticated( struct SRPUser * ) { return 0; }
int CALL_CONV srp_user_get_session_key_length( struct SRPUser * ) { return 0; }
void CALL_CONV srp_user_start_authentication( struct SRPUser *, const char **username,
	const unsigned char **bytes_A, int *len_A ) { *username = ""; *bytes_A = NULL; *len_A = 0; }
void CALL_CONV srp_user_process_challenge( struct SRPUser *, const unsigned char *, int,
	const unsigned char *, int, const unsigned char **bytes_M, int *len_M ) { *bytes_M = NULL; if (len_M) *len_M = 0; }
void CALL_CONV srp_user_verify_session( struct SRPUser *, const unsigned char * ) {}
