
REQUEST DBFCDX
ANNOUNCE KEYTEST

INIT PROCEDURE RegisterTest()
   RddRegister( "KEYTEST", RDT_FULL )
   RETURN

FUNCTION KEYTEST_GETFUNCTABLE( pCount, pTable, pSuper, nID )
   LOCAL aMethods[ UR_METHODCOUNT ]
   aMethods[ UR_ORDINFO ] := @CACHE_ORDINFO()
   RETURN USRRDD_GETFUNCTABLE( pCount, pTable, pSuper, nID, "DBFCDX", aMethods )

PROCEDURE Main()
   LOCAL aData[ WA_SIZEOF ], aTag[ OI_WHILEINDEX ], aOther
   LOCAL aStruct := { { "NAME", "C", 10, 0 }, { "QTY", "N", 5, 0 }, { "DAY1", "D", 8, 0 } }
   LOCAL cKey

   dbCreate( "fixture", aStruct, "DBFCDX", .T., "ORIGINAL" )
   dbAppend()
   FieldPut( 1, "Ada" )
   FieldPut( 2, 12 )
   FieldPut( 3, SToD( "20240229" ) )
   INDEX ON Upper( FIELD->NAME ) TAG BYNAME TO fixture
   cKey := OrdKeyVal()
   dbCloseArea()
   SET AUTOPEN OFF
   dbUseArea( .T., "KEYTEST", "fixture", "PROBE" )
   aTag[ OI_NAME ] := "BYNAME"
   aTag[ OI_BAGNAME ] := "FIXTURE"
   aTag[ OI_INDEXTYPE ] := "C"
   aTag[ OI_INDEXKEYSIZE ] := 10
   aTag[ OI_UNIQUE ] := .F.
   aTag[ OI_EXPRESSION ] := "Upper(NAME)"
   aTag[ OI_EXPRESSIONBLOCK ] := {|| Upper( FIELD->NAME ) }
   aOther := AClone( aTag )
   aOther[ OI_NAME ] := "BYQTY"
   aOther[ OI_UNIQUE ] := .T.
   aOther[ OI_EXPRESSIONBLOCK ] := {|| FIELD->QTY * 2 }
   aData[ WA_ORDINFO ] := { aTag, aOther }
   aData[ WA_RECNO ] := 1
   aData[ WA_ORDER ] := 0
   USRRDD_AREADATA( Select(), aData )
   Check( OrdKeyVal() == NIL, "natural order" )
   aData[ WA_ORDER ] := 1
   Check( OrdKeyVal() == cKey .AND. cKey == "ADA       ", "computed CDX key" )
   Check( OrdNumber( "by_qty" ) == 2 .AND. OrdNumber( "unknown" ) == 0, "named lookup" )
   Check( OrdNumber( "BYNAME", "other" ) == 0, "different bag" )
   Check( OrdIsUnique( "BYQTY" ) .AND. ! OrdIsUnique(), "unique metadata" )
   Check( OrdNumber() == 1 .AND. RecNo() == 1, "unchanged focus" )
   aData[ WA_ORDER ] := 2
   Check( OrdKeyVal() == 24, "numeric key" )
   aOther[ OI_EXPRESSIONBLOCK ] := {|| FIELD->DAY1 }
   Check( OrdKeyVal() == SToD( "20240229" ), "date key" )
   aOther[ OI_EXPRESSIONBLOCK ] := {|| FIELD->QTY < 1 }
   Check( OrdKeyVal() == .F., "false key" )
   dbSkip()
   Check( Eof() .AND. OrdKeyVal() == NIL, "EOF" )
   dbGoTop()
   aData[ WA_RECNO ] := 0
   Check( OrdKeyVal() == NIL, "unpositioned" )
   dbCloseArea()
   ? "ORDINFO passed"
   RETURN

STATIC PROCEDURE Check( lOK, cName )
   IF ! lOK
      ? "FAILED", cName
      ErrorLevel( 1 )
      QUIT
   ENDIF
   RETURN

// The scope setter normally reports errors through the Caché client.
STATIC PROCEDURE Cache_Unsupported( nWA, cReason )
   HB_SYMBOL_UNUSED( nWA )
   Check( .F., cReason )
   RETURN
